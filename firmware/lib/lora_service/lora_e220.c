#include "lora_e220.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static const char *TAG = "LORA_E220";

#define AUX_SETTLE_MS 2u          /* datasheet: wait 2 ms after AUX rising  */
#define MODE_SWITCH_GUARD_MS 2u   /* extra guard after GPIO lines toggled    */
#define UART_TX_DONE_MS 200u      /* max time to flush one TX burst          */
#define CMD_RESPONSE_MS 1000u     /* config-command round-trip timeout       */
#define RSSI_RESPONSE_MS 500u     /* RSSI command response timeout           */
#define INIT_AUX_TIMEOUT_MS 2000u /* startup self-check timeout              */
#define SEND_AUX_TIMEOUT_MS 2000u /* wait-for-idle before each send          */

static esp_err_t set_mode_unlocked(lora_e220_t *dev, lora_mode_t mode);
static esp_err_t wait_rising_from_task(lora_e220_t *dev, uint32_t timeout_ms);

static void IRAM_ATTR aux_isr(void *arg)
{
    lora_e220_t *dev = (lora_e220_t *)arg;

    /*
     * Cache the task handle atomically.  The handle stored in the struct is
     * written by the task that is currently blocking in wait_rising_from_task.
     * We read it once here so we use a consistent value.
     */
    TaskHandle_t handle = dev->task_handle;
    if (!handle)
        return;

    dev->aux_event = gpio_get_level(dev->aux_pin)
                         ? AUX_EVENT_RISING
                         : AUX_EVENT_FALLING;

    BaseType_t hp = pdFALSE;
    vTaskNotifyGiveFromISR(handle, &hp);
    if (hp)
        portYIELD_FROM_ISR();
}

/* =========================================================
 *  Internal: wait for AUX rising edge from the calling task.
 *  Caller must hold the mutex (or be in init before the mutex exists).
 * ========================================================= */
static esp_err_t wait_rising_from_task(lora_e220_t *dev, uint32_t timeout_ms)
{
    /* Register this task so the ISR can wake us. */
    dev->task_handle = xTaskGetCurrentTaskHandle();

    /* Fast path: already high. */
    if (gpio_get_level(dev->aux_pin) == 1)
    {
        /* Still settle for 2 ms as the datasheet requires. */
        vTaskDelay(pdMS_TO_TICKS(AUX_SETTLE_MS));
        return ESP_OK;
    }

    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);

    for (;;)
    {
        TickType_t now = xTaskGetTickCount();
        TickType_t remaining = deadline - now;

        /* Tick-counter wrapped or timeout expired. */
        if ((int32_t)remaining <= 0)
        {
            ESP_LOGW(TAG, "wait_rising timeout (%" PRIu32 " ms)", timeout_ms);
            return ESP_ERR_TIMEOUT;
        }

        if (ulTaskNotifyTake(pdTRUE, remaining) == 0)
        {
            /* ulTaskNotifyTake returned 0: timed out. */
            ESP_LOGW(TAG, "wait_rising timeout (%" PRIu32 " ms)", timeout_ms);
            return ESP_ERR_TIMEOUT;
        }

        if (dev->aux_event == AUX_EVENT_RISING)
        {
            vTaskDelay(pdMS_TO_TICKS(AUX_SETTLE_MS));
            return ESP_OK;
        }
        /* Got a falling-edge notification – keep waiting. */
    }
}

/* =========================================================
 *  Internal: wait for AUX falling edge (module busy signal).
 *  Used to detect the start of a receive burst when needed.
 * ========================================================= */
static esp_err_t wait_falling_from_task(lora_e220_t *dev, uint32_t timeout_ms)
{
    dev->task_handle = xTaskGetCurrentTaskHandle();

    if (gpio_get_level(dev->aux_pin) == 0)
        return ESP_OK;

    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(timeout_ms);

    for (;;)
    {
        TickType_t remaining = deadline - xTaskGetTickCount();
        if ((int32_t)remaining <= 0)
            return ESP_ERR_TIMEOUT;

        if (ulTaskNotifyTake(pdTRUE, remaining) == 0)
            return ESP_ERR_TIMEOUT;

        if (dev->aux_event == AUX_EVENT_FALLING)
            return ESP_OK;
    }
}

/* =========================================================
 *  Internal: mode switch WITHOUT locking the mutex.
 *  All callers that hold the mutex must use this.
 * ========================================================= */
static esp_err_t set_mode_unlocked(lora_e220_t *dev, lora_mode_t mode)
{
    if (dev->current_mode == mode)
        return ESP_OK;

    /*
     * Datasheet §6.1: Mode switching is only valid when AUX=1.
     * If AUX is low the module is busy; we wait for it to go high first.
     */
    esp_err_t err = wait_rising_from_task(dev, 1000);
    if (err != ESP_OK)
    {
        ESP_LOGW(TAG, "set_mode: AUX not ready before switch, proceeding anyway");
        /* Non-fatal: attempt the switch anyway. */
    }

    /* Apply M0/M1 according to datasheet Table 6 */
    switch (mode)
    {
    case LORA_MODE_NORMAL:
        gpio_set_level(dev->m0_pin, 0);
        gpio_set_level(dev->m1_pin, 0);
        break;
    case LORA_MODE_WOR_TX:
        gpio_set_level(dev->m0_pin, 1);
        gpio_set_level(dev->m1_pin, 0);
        break;
    case LORA_MODE_WOR_RX:
        gpio_set_level(dev->m0_pin, 0);
        gpio_set_level(dev->m1_pin, 1);
        break;
    case LORA_MODE_SLEEP:
        gpio_set_level(dev->m0_pin, 1);
        gpio_set_level(dev->m1_pin, 1);
        break;
    default:
        return ESP_ERR_INVALID_ARG;
    }

    /*
     * Datasheet §5.6.3 / §6.5: When switching FROM sleep (mode 3) or after
     * power-on, the module resets parameters and AUX goes low then high.
     * Datasheet §6.1 note 3: after switching, do not use the new mode until
     * AUX rising edge has been stable for 2 ms.
     */
    bool from_sleep = (dev->current_mode == LORA_MODE_SLEEP);
    dev->current_mode = mode;

    vTaskDelay(pdMS_TO_TICKS(50));
    if (from_sleep || mode == LORA_MODE_SLEEP)
    {
        /*
         * The module will self-reinitialise; AUX can stay low for a while.
         * Give it up to 2 s (covers the "reset user parameters" path).
         */
        err = wait_rising_from_task(dev, 2000);
    }
    else
    {
        /*
         * Normal mode switch: datasheet says 1 ms for idle state, 2 ms to
         * start operating in new mode.  We wait for AUX rising + 2 ms settle
         * (already done inside wait_rising_from_task).
         */
        err = wait_rising_from_task(dev, 500);
    }

    if (err != ESP_OK)
    {
        ESP_LOGW(TAG, "set_mode: AUX did not rise after switch to mode %d", mode);
        /* Return the error so the caller can decide what to do. */
        return err;
    }

    ESP_LOGI(TAG, "Mode → %d", mode);
    return ESP_OK;
}

esp_err_t lora_e220_init(lora_e220_t *dev, uart_port_t uart, int tx_io, int rx_io, int aux_io, int m0_io, int m1_io, lora_mode_t tx_mode, lora_mode_t rx_mode)
{
    if (!dev)
        return ESP_ERR_INVALID_ARG;

    memset(dev, 0, sizeof(*dev));

    dev->uart_port = uart;
    dev->aux_pin = (gpio_num_t)aux_io;
    dev->m0_pin = (gpio_num_t)m0_io;
    dev->m1_pin = (gpio_num_t)m1_io;
    dev->tx_mode = tx_mode;
    dev->rx_mode = rx_mode;
    dev->current_mode = LORA_MODE_NORMAL;
    dev->aux_event = AUX_EVENT_NONE;
    dev->task_handle = xTaskGetCurrentTaskHandle();

    dev->mutex = xSemaphoreCreateMutex();
    if (!dev->mutex)
    {
        ESP_LOGE(TAG, "Failed to create mutex");
        return ESP_ERR_NO_MEM;
    }

    uart_config_t uart_config = {
        .baud_rate = 9600,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_param_config(uart, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(uart, tx_io, rx_io, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

    ESP_ERROR_CHECK(uart_driver_install(uart, 1024, 512, 0, NULL, 0));

    gpio_config_t io_conf = {
        .intr_type = GPIO_INTR_ANYEDGE,
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = (1ULL << dev->aux_pin),
        .pull_up_en = 1,
        .pull_down_en = 0,
    };
    ESP_ERROR_CHECK(gpio_config(&io_conf));

    esp_err_t err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
    {
        ESP_LOGE(TAG, "gpio_install_isr_service failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_ERROR_CHECK(gpio_isr_handler_add(dev->aux_pin, aux_isr, dev));

    io_conf.intr_type = GPIO_INTR_DISABLE;
    io_conf.mode = GPIO_MODE_OUTPUT;
    io_conf.pin_bit_mask = (1ULL << dev->m0_pin) | (1ULL << dev->m1_pin);
    io_conf.pull_up_en = 0;
    ESP_ERROR_CHECK(gpio_config(&io_conf));

    gpio_set_level(dev->m0_pin, 0);
    gpio_set_level(dev->m1_pin, 0);

    err = wait_rising_from_task(dev, INIT_AUX_TIMEOUT_MS);
    if (err != ESP_OK)
    {
        ESP_LOGW(TAG, "Module did not signal AUX high after power-on "
                      "(timeout %d ms).  Continuing anyway.",
                 INIT_AUX_TIMEOUT_MS);
        /* Don't hard-fail – the AUX pin might not be wired. */
    }

    uart_flush(dev->uart_port);

    ESP_LOGI(TAG, "E220 driver initialised (UART%d, AUX=%d, M0=%d, M1=%d)",
             uart, aux_io, m0_io, m1_io);
    return ESP_OK;
}

void lora_e220_deinit(lora_e220_t *dev)
{
    if (!dev)
        return;

    gpio_isr_handler_remove(dev->aux_pin);
    uart_driver_delete(dev->uart_port);

    if (dev->mutex)
    {
        vSemaphoreDelete(dev->mutex);
        dev->mutex = NULL;
    }
}

esp_err_t lora_e220_wait_rising(lora_e220_t *dev, uint32_t timeout_ms)
{
    return wait_rising_from_task(dev, timeout_ms);
}

esp_err_t lora_e220_set_mode(lora_e220_t *dev, lora_mode_t mode)
{
    if (!dev)
        return ESP_ERR_INVALID_ARG;

    if (xSemaphoreTake(dev->mutex, pdMS_TO_TICKS(2000)) != pdTRUE)
    {
        ESP_LOGE(TAG, "set_mode: mutex timeout");
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = set_mode_unlocked(dev, mode);
    xSemaphoreGive(dev->mutex);
    return err;
}

esp_err_t lora_e220_get_rssi(lora_e220_t *dev, e220_rssi_t *rssi)
{
    if (!dev || !rssi)
        return ESP_ERR_INVALID_ARG;

    if (xSemaphoreTake(dev->mutex, pdMS_TO_TICKS(2000)) != pdTRUE)
    {
        return ESP_ERR_TIMEOUT;
    }

    esp_err_t ret = ESP_OK;

    /* RSSI read works in NORMAL or WOR_TX (not SLEEP). */
    lora_mode_t prev = dev->current_mode;
    if (prev == LORA_MODE_SLEEP || prev == LORA_MODE_WOR_RX)
    {
        ret = set_mode_unlocked(dev, LORA_MODE_NORMAL);
        if (ret != ESP_OK)
            goto done;
    }

    uart_flush(dev->uart_port);

    /*
     * The command format from the datasheet is:
     *   C0 C1 C2 C3  <start_addr>  <length>
     * where start_addr=0x00, length=0x02 reads ambient RSSI and last-packet RSSI.
     * Note: datasheet says "address can only start from 00".
     */
    const uint8_t cmd[6] = {0xC0, 0xC1, 0xC2, 0xC3, 0x00, 0x02};

    /* Wait for module to be idle before issuing command. */
    ret = wait_rising_from_task(dev, 1000);
    if (ret != ESP_OK)
        goto restore;

    uart_write_bytes(dev->uart_port, cmd, sizeof(cmd));
    ret = uart_wait_tx_done(dev->uart_port, pdMS_TO_TICKS(UART_TX_DONE_MS));
    if (ret != ESP_OK)
        goto restore;

    /*
     * Expected response: C1 00 02 <ambient_rssi> <last_packet_rssi>
     * = 5 bytes total.
     */
    uint8_t buf[5] = {0};
    int len = uart_read_bytes(dev->uart_port, buf, sizeof(buf),
                              pdMS_TO_TICKS(RSSI_RESPONSE_MS));

    if (len == 5 && buf[0] == 0xC1 && buf[1] == 0x00 && buf[2] == 0x02)
    {
        /*
         * Convert raw byte to dBm:  dBm = -(256 - raw_byte)
         * Equivalently: cast to int8_t gives the negative value directly
         * because raw_byte is ≤ 255, and -(256 - x) = x - 256.
         * For raw=0x7F (127): dBm = -(256-127) = -129 (very weak).
         * For raw=0xD4 (212): dBm = -(256-212) = -44  (strong).
         */
        rssi->ambient_dbm = (int8_t)((int16_t)buf[3] - 256);
        rssi->last_packet_dbm = (int8_t)((int16_t)buf[4] - 256);
        ret = ESP_OK;
    }
    else
    {
        ESP_LOGE(TAG, "get_rssi: bad response len=%d hdr=0x%02X", len, buf[0]);
        ret = ESP_FAIL;
    }

restore:
    if (prev != dev->current_mode)
    {
        /* Best-effort restore; ignore error to preserve ret from above. */
        (void)set_mode_unlocked(dev, prev);
    }

done:
    xSemaphoreGive(dev->mutex);
    return ret;
}

esp_err_t lora_e220_get_configuration(lora_e220_t *dev,
                                      e220_configuration_t *cfg)
{
    if (!dev || !cfg) return ESP_ERR_INVALID_ARG;

    if (xSemaphoreTake(dev->mutex, pdMS_TO_TICKS(2000)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    lora_mode_t prev = dev->current_mode;
    esp_err_t ret = set_mode_unlocked(dev, LORA_MODE_SLEEP);
    if (ret != ESP_OK) goto done;

    uart_flush(dev->uart_port);

    /* Read 8 bytes starting at address 0x00 */
    const uint8_t cmd[3] = {0xC1, 0x00, 0x08};
    uart_write_bytes(dev->uart_port, cmd, sizeof(cmd));
    ret = uart_wait_tx_done(dev->uart_port, pdMS_TO_TICKS(UART_TX_DONE_MS));
    if (ret != ESP_OK) goto restore;

    /*
     * Response: C1 00 08 <addh> <addl> <reg0> <reg1> <ch> <reg3> <ch> <cl>
     *           = 3 header bytes + 8 data bytes = 11 bytes total.
     */
    uint8_t buf[11] = {0};
    int len = uart_read_bytes(dev->uart_port, buf, sizeof(buf),
                              pdMS_TO_TICKS(CMD_RESPONSE_MS));

    if (len == 11 && buf[0] == 0xC1 && buf[1] == 0x00 && buf[2] == 0x08) {
        /* Copy the 8 payload bytes into the matching struct fields. */
        cfg->addh    = buf[3];
        cfg->addl    = buf[4];
        cfg->reg0    = buf[5];
        cfg->reg1    = buf[6];
        cfg->ch      = buf[7];
        cfg->reg3    = buf[8];
        cfg->crypt_h = buf[9];   /* always reads 0x00 (write-only per spec) */
        cfg->crypt_l = buf[10];
        ret = ESP_OK;
    } else {
        ESP_LOGE(TAG, "get_configuration failed: len=%d hdr=0x%02X", len, buf[0]);
        ret = ESP_FAIL;
    }

restore:
    (void)set_mode_unlocked(dev, prev);
done:
    xSemaphoreGive(dev->mutex);
    return ret;
}

/* =========================================================
 *  Public: lora_e220_set_configuration
 * ========================================================= */
esp_err_t lora_e220_set_configuration(lora_e220_t *dev,
                                      e220_configuration_t *cfg,
                                      bool save)
{
    if (!dev || !cfg) return ESP_ERR_INVALID_ARG;

    if (xSemaphoreTake(dev->mutex, pdMS_TO_TICKS(2000)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    lora_mode_t prev = dev->current_mode;
    esp_err_t ret = set_mode_unlocked(dev, LORA_MODE_SLEEP);
    if (ret != ESP_OK) goto done;

    cfg->command          = save ? 0xC0 : 0xC2;
    cfg->starting_address = 0x00;
    cfg->length           = 0x08;

    uart_flush(dev->uart_port);
    uart_write_bytes(dev->uart_port, (const uint8_t *)cfg, 11);
    ret = uart_wait_tx_done(dev->uart_port, pdMS_TO_TICKS(UART_TX_DONE_MS));
    if (ret != ESP_OK) goto restore;

    uint8_t buf[11] = {0};
    int len = uart_read_bytes(dev->uart_port, buf, sizeof(buf),
                              pdMS_TO_TICKS(CMD_RESPONSE_MS));

    if (len == 11 && buf[0] == 0xC1 && buf[1] == 0x00 && buf[2] == 0x08) {
        ret = ESP_OK;
    } else {
        ESP_LOGE(TAG, "set_configuration failed: len=%d hdr=0x%02X", len, buf[0]);
        ret = ESP_FAIL;
    }

restore:
    (void)set_mode_unlocked(dev, prev);
done:
    xSemaphoreGive(dev->mutex);
    return ret;
}

/* =========================================================
 *  Public: lora_e220_get_module_info
 * ========================================================= */
esp_err_t lora_e220_get_module_info(lora_e220_t *dev,
                                    e220_module_info_t *info)
{
    if (!dev || !info) return ESP_ERR_INVALID_ARG;

    if (xSemaphoreTake(dev->mutex, pdMS_TO_TICKS(2000)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    lora_mode_t prev = dev->current_mode;
    esp_err_t ret = set_mode_unlocked(dev, LORA_MODE_SLEEP);
    if (ret != ESP_OK) goto done;

    uart_flush(dev->uart_port);

    /* Read 3 bytes starting at address 0x08 (model, version, features) */
    const uint8_t cmd[3] = {0xC1, 0x08, 0x03};
    uart_write_bytes(dev->uart_port, cmd, sizeof(cmd));
    ret = uart_wait_tx_done(dev->uart_port, pdMS_TO_TICKS(UART_TX_DONE_MS));
    if (ret != ESP_OK) goto restore;

    /* Response: C1 08 03 <model> <version> <features>  = 6 bytes */
    uint8_t buf[6] = {0};
    int len = uart_read_bytes(dev->uart_port, buf, sizeof(buf),
                              pdMS_TO_TICKS(CMD_RESPONSE_MS));

    ESP_LOGD(TAG, "module_info: len=%d [%02X %02X %02X %02X %02X %02X]",
             len, buf[0], buf[1], buf[2], buf[3], buf[4], buf[5]);

    if (len == 6 && buf[0] == 0xC1 && buf[1] == 0x08 && buf[2] == 0x03) {
        info->model    = buf[3];
        info->version  = buf[4];
        info->features = buf[5];
        ret = ESP_OK;
    } else {
        ESP_LOGE(TAG, "get_module_info failed: len=%d", len);
        ret = ESP_FAIL;
    }

restore:
    (void)set_mode_unlocked(dev, prev);
done:
    xSemaphoreGive(dev->mutex);
    return ret;
}

bool lora_e220_is_idle(lora_e220_t *dev)
{
    return gpio_get_level(dev->aux_pin) == 1;
}

esp_err_t lora_e220_send(lora_e220_t *dev, const uint8_t *data, size_t len)
{
    if (!dev || !data || len == 0) return ESP_ERR_INVALID_ARG;

    /*
     * The module's internal TX buffer is 400 bytes.  Sending more than that
     * in one call will cause data loss.  Warn the caller.
     */
    if (len > 400) {
        ESP_LOGW(TAG, "send: payload %u bytes exceeds 400-byte buffer – "
                      "split your data into smaller chunks", (unsigned)len);
    }

    if (xSemaphoreTake(dev->mutex, pdMS_TO_TICKS(5000)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }

    esp_err_t ret = ESP_OK;

    /* Switch to TX mode if needed. */
    if (dev->current_mode != dev->tx_mode) {
        ret = set_mode_unlocked(dev, dev->tx_mode);
        if (ret != ESP_OK) goto done;
    }

    /* Wait for module to be idle (AUX high) before writing data. */
    ret = wait_rising_from_task(dev, SEND_AUX_TIMEOUT_MS);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "send: module not idle after %d ms", SEND_AUX_TIMEOUT_MS);
        goto done;
    }

    int written = uart_write_bytes(dev->uart_port, data, len);
    if (written != (int)len) {
        ESP_LOGE(TAG, "send: uart_write_bytes wrote %d of %u bytes",
                 written, (unsigned)len);
        ret = ESP_FAIL;
        goto done;
    }

    ret = uart_wait_tx_done(dev->uart_port, pdMS_TO_TICKS(UART_TX_DONE_MS));
    if (ret != ESP_OK) goto done;

    /* Switch to RX mode (if different from TX mode). */
    if (dev->rx_mode != dev->tx_mode) {
        ret = set_mode_unlocked(dev, dev->rx_mode);
        if (ret != ESP_OK) goto done;
    }

    /*
     * Wait for module to finish transmitting over the air.
     * AUX goes low while the wireless TX is in progress and rises again
     * when the buffer is drained to the RF chip.
     * Note: per datasheet AUX=1 doesn't guarantee the LAST packet is done,
     * but it's the best signal we have from the module.
     */
    ret = wait_rising_from_task(dev, SEND_AUX_TIMEOUT_MS);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "send: AUX did not rise after TX – data may still be in flight");
        ret = ESP_OK; /* treat as non-fatal for the dog-tracker use-case */
    }

done:
    xSemaphoreGive(dev->mutex);
    return ret;
}

esp_err_t lora_e220_receive(lora_e220_t *dev,
                            uint8_t *data, size_t max_len,
                            size_t *out_len, uint32_t timeout_ms)
{
    if (!dev || !data || !out_len || max_len == 0) return ESP_ERR_INVALID_ARG;

    *out_len = 0;

    /*
     * receive() does NOT take the mutex for its entire duration because
     * that would block send() and config calls for as long as the timeout.
     * It is safe to call uart_read_bytes concurrently; the UART driver is
     * thread-safe.  We do a quick mutex-protected mode check at the start.
     */
    if (xSemaphoreTake(dev->mutex, pdMS_TO_TICKS(500)) == pdTRUE) {
        /* Ensure we are in RX mode. */
        if (dev->current_mode != dev->rx_mode) {
            (void)set_mode_unlocked(dev, dev->rx_mode);
        }
        xSemaphoreGive(dev->mutex);
    }

    int len = uart_read_bytes(dev->uart_port, data, (uint32_t)max_len,
                              pdMS_TO_TICKS(timeout_ms));
    if (len < 0) return ESP_FAIL;

    *out_len = (size_t)len;
    return ESP_OK;
}

const char *lora_e220_get_parity_desc(uint8_t p)
{
    switch (p & 0x03) {
    case 0:  return "8N1 (None)";
    case 1:  return "8O1 (Odd)";
    case 2:  return "8E1 (Even)";
    default: return "8N1 (None)";  /* 11 = same as 00 per datasheet */
    }
}

const char *lora_e220_get_baud_desc(uint8_t b)
{
    switch (b & 0x07) {
    case 0: return "1200 bps";
    case 1: return "2400 bps";
    case 2: return "4800 bps";
    case 3: return "9600 bps";
    case 4: return "19200 bps";
    case 5: return "38400 bps";
    case 6: return "57600 bps";
    case 7: return "115200 bps";
    }
    return "Unknown";
}

const char *lora_e220_get_air_rate_desc(uint8_t a)
{
    switch (a & 0x07) {
    case 0: /* fall-through */
    case 1: /* fall-through */
    case 2: return "2.4 kbps";
    case 3: return "4.8 kbps";
    case 4: return "9.6 kbps";
    case 5: return "19.2 kbps";
    case 6: return "38.4 kbps";
    case 7: return "62.5 kbps";
    }
    return "Unknown";
}

const char *lora_e220_get_power_desc(uint8_t p)
{
    switch (p & 0x03) {
    case 0: return "30 dBm";
    case 1: return "27 dBm";
    case 2: return "24 dBm";
    case 3: return "21 dBm";
    }
    return "Unknown";
}

const char *lora_e220_get_wor_desc(uint8_t w)
{
    switch (w & 0x07) {
    case 0: return "500 ms";
    case 1: return "1000 ms";
    case 2: return "1500 ms";
    case 3: return "2000 ms";
    case 4: return "2500 ms";
    case 5: return "3000 ms";
    case 6: return "3500 ms";
    case 7: return "4000 ms";
    }
    return "Unknown";
}

const char *lora_e220_get_sub_packet_desc(uint8_t s)
{
    switch ((s >> 6) & 0x03) {
    case 0: return "200 bytes";
    case 1: return "128 bytes";
    case 2: return "64 bytes";
    case 3: return "32 bytes";
    }
    return "Unknown";
}