#include "gps_service.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include <string.h>
#include <time.h>
#include <sys/time.h>

static const char *TAG = "GPS_SVC";

#define UBX_SYNC1 0xB5
#define UBX_SYNC2 0x62

#define UBX_NAV_CLASS 0x01
#define UBX_ACK_CLASS 0x05
#define UBX_CFG_CLASS 0x06

#define UBX_NAV_PVT 0x07
#define UBX_NAV_DOP 0x04
#define UBX_NAV_SAT 0x35

#define UBX_CFG_NAV5 0x24
#define UBX_CFG_NAVX5 0x23

#define UBX_ACK_NAK 0x00
#define UBX_ACK_ACK 0x01

#define UBX_MAX_PAYLOAD 512

#pragma pack(push, 1)

typedef struct
{
    uint32_t iTOW;
    uint16_t year;
    uint8_t month, day, hour, min, sec, valid;
    uint32_t tAcc;
    int32_t nano;
    uint8_t fixType;
    uint8_t flags;
    uint8_t flags2;
    uint8_t numSV;
    int32_t lon;
    int32_t lat;
    int32_t height;
    int32_t hMSL;
    uint32_t hAcc;
    uint32_t vAcc;
    int32_t velN;
    int32_t velE;
    int32_t velD;
    int32_t gSpeed;
    int32_t headMot;
    uint32_t sAcc;
    uint32_t headAcc;
    uint16_t pDOP;
} ubx_nav_pvt_t;

typedef struct
{
    uint32_t iTOW;
    uint16_t gDOP;
    uint16_t pDOP;
    uint16_t tDOP;
    uint16_t vDOP;
    uint16_t hDOP;
    uint16_t nDOP;
    uint16_t eDOP;
} ubx_nav_dop_t;

typedef struct
{
    uint8_t gnssId;
    uint8_t svId;
    uint8_t cno;
    int8_t elev;
    int16_t azim;
    int16_t prRes;
    uint32_t flags;
} nav_sat_sv_t;

typedef struct
{
    uint32_t iTOW;
    uint8_t version;
    uint8_t numSvs;
    uint8_t reserved[2];
    nav_sat_sv_t sv[1];
} ubx_nav_sat_t;

#pragma pack(pop)

typedef enum
{
    S_SYNC1,
    S_SYNC2,
    S_CLASS,
    S_ID,
    S_LEN1,
    S_LEN2,
    S_PAYLOAD,
    S_CKA,
    S_CKB
} ubx_state_t;

typedef struct __attribute__((packed))
{
    uint8_t msgVer;
    uint8_t numTrkChHw;
    uint8_t numTrkChUse;
    uint8_t numConfigBlocks;
    struct __attribute__((packed))
    {
        uint8_t gnssId;
        uint8_t resTrkCh;
        uint8_t maxTrkCh;
        uint8_t reserved1;
        uint32_t flags;
    } blocks[4];
} cfg_gnss;

typedef struct
{
    uint8_t gps;
    uint8_t glonass;
    uint8_t galileo;
    uint8_t beidou;
    uint8_t total;
    uint8_t strong;
} sat_stats_t;

typedef enum
{
    ENV_POOR,
    ENV_NORMAL,
    ENV_OPEN
} gnss_env_t;

static gnss_env_t classify_env(sat_stats_t s)
{
    if (s.total < 10)
        return ENV_POOR;

    if (s.total < 18)
        return ENV_NORMAL;

    return ENV_OPEN;
}

static void parse_nav_pvt(gps_service_t *svc, uint8_t *payload)
{
    ubx_nav_pvt_t *p = (ubx_nav_pvt_t *)payload;

    xSemaphoreTake(svc->data_mutex, portMAX_DELAY);

    svc->data.fix_type = p->fixType;
    svc->data.fix_ok = p->flags & 0x01;

    svc->data.year = p->year;
    svc->data.month = p->month;
    svc->data.day = p->day;
    svc->data.hour = p->hour;
    svc->data.min = p->min;
    svc->data.sec = p->sec;
    
    svc->data.date_valid = (p->valid & 0x01) != 0;
    svc->data.time_valid = (p->valid & 0x02) != 0;

    svc->data.latitude = p->lat * 1e-7;
    svc->data.longitude = p->lon * 1e-7;

    svc->data.altitude = p->hMSL / 1000.0f;
    svc->data.vertical_accuracy = p->vAcc / 1000.0f;

    svc->data.speed_kmph = (p->gSpeed / 1000.0f) * 3.6f;
    svc->data.course_over_ground = p->headMot * 1e-5f;

    svc->data.satellites_used = p->numSV;
    svc->data.horizontal_accuracy = p->hAcc / 1000.0f;

    svc->data.last_iTOW = p->iTOW;
    svc->data.last_update_us = esp_timer_get_time();

    xSemaphoreGive(svc->data_mutex);
}

esp_err_t gps_service_sync_system_time(gps_service_t *service)
{
    if (!service)
        return ESP_ERR_INVALID_ARG;

    gps_data_t data;
    esp_err_t err = gps_service_get_data(service, &data);
    if (err != ESP_OK)
        return err;

    if (!data.time_valid || !data.date_valid)
    {
        ESP_LOGW(TAG, "Cannot sync time: GPS time/date not valid yet");
        return ESP_ERR_INVALID_STATE;
    }

    struct tm tm = {0};
    tm.tm_year = data.year - 1900;
    tm.tm_mon = data.month - 1;
    tm.tm_mday = data.day;
    tm.tm_hour = data.hour;
    tm.tm_min = data.min;
    tm.tm_sec = data.sec;

    time_t now = mktime(&tm);
    struct timeval tv = { .tv_sec = now, .tv_usec = 0 };
    settimeofday(&tv, NULL);

    ESP_LOGI(TAG, "System time synchronized with GPS: %04d-%02d-%02d %02d:%02d:%02d UTC",
             data.year, data.month, data.day, data.hour, data.min, data.sec);

    return ESP_OK;
}

static void parse_nav_dop(gps_service_t *svc, uint8_t *payload)
{
    ubx_nav_dop_t *dop = (ubx_nav_dop_t *)payload;

    xSemaphoreTake(svc->data_mutex, portMAX_DELAY);

    svc->data.hdop = dop->hDOP / 100.0f;
    svc->data.vdop = dop->vDOP / 100.0f;
    svc->data.pdop = dop->pDOP / 100.0f;

    xSemaphoreGive(svc->data_mutex);
}

static void parse_nav_sat(gps_service_t *svc, uint8_t *payload)
{
    ubx_nav_sat_t *sat = (ubx_nav_sat_t *)payload;

    uint8_t total = 0;
    uint8_t strong = 0;
    uint8_t gps_used = 0;
    uint8_t glonass_used = 0;
    uint8_t galileo_used = 0;
    uint8_t beidou_used = 0;

    xSemaphoreTake(svc->data_mutex, portMAX_DELAY);

    for (int i = 0; i < sat->numSvs; i++)
    {
        nav_sat_sv_t *sv = &sat->sv[i];

        if (!(sv->flags & 0x01))
            continue;

        total++;

        if (sv->cno > 35)
            strong++;

        switch (sv->gnssId)
        {
        case 0:
            gps_used++;
            break;
        case 6:
            glonass_used++;
            break;
        case 2:
            galileo_used++;
            break;
        case 3:
            beidou_used++;
            break;
        }
    }

    svc->data.satellites_visible = total;
    svc->data.satellites_used = gps_used + glonass_used + galileo_used + beidou_used;
    svc->data.satellites_strong = strong;

    svc->data.gps_count = gps_used;
    svc->data.glonass_count = glonass_used;
    svc->data.galileo_count = galileo_used;
    svc->data.beidou_count = beidou_used;

    xSemaphoreGive(svc->data_mutex);
}

static void adaptive_update(gps_service_t *svc, sat_stats_t s)
{
    static gnss_env_t last_env = -1;

    gnss_env_t env = classify_env(s);

    if (env == last_env)
        return;

    last_env = env;

    ESP_LOGI(TAG, "GNSS environment changed: %d (sats=%d strong=%d)",
             env, s.total, s.strong);

    switch (env)
    {
    case ENV_POOR:
        gps_service_set_update_rate(svc, 1000);
        gps_service_set_power_save(svc, false, 0);
        break;

    case ENV_NORMAL:
        gps_service_set_update_rate(svc, 1000);
        gps_service_set_power_save(svc, false, 0);
        break;

    case ENV_OPEN:
        gps_service_set_update_rate(svc, 2000);
        gps_service_set_power_save(svc, true, 5000);
        break;
    }
}

static void handle_ack(gps_service_t *svc, uint8_t *payload, uint8_t id)
{
    if (id == UBX_ACK_ACK)
        xEventGroupSetBits(svc->ack_event, 1);
    else
        xEventGroupSetBits(svc->ack_event, 2);
}

static void parse_cfg_nav5(gps_service_t *svc, uint8_t *payload)
{
    uint8_t dynModel = payload[2];
    uint8_t fixMode = payload[3];
    uint8_t minElev = payload[26];
    uint16_t pdop = payload[28] | (payload[29] << 8);

    ESP_LOGI(TAG, "CFG-NAV5 Query Result: dynModel=%d, fixMode=%d, minElev=%d, pDOP_limit=%.1f",
             dynModel, fixMode, minElev, pdop / 10.0f);
}

static void parse_cfg_navx5(gps_service_t *svc, uint8_t *payload)
{
    uint16_t version = payload[0] | (payload[1] << 8);
    uint16_t mask1 = payload[2] | (payload[3] << 8);
    uint32_t mask2 = payload[4] | (payload[5] << 8) | (payload[6] << 16) | (payload[7] << 24);
    uint8_t minSats = payload[10];
    uint8_t maxSats = payload[11];
    uint8_t minCno = payload[12];
    uint8_t aopCfg = payload[27];
    bool assistNowOffline = (mask1 >> 11) & 0x01;
    bool assistNowAutonomous = (aopCfg & 0x01);

    ESP_LOGI(TAG, "CFG-NAVX5 (Ver %d) Parsed: mask1=0x%04X, mask2=0x%08X", version, mask1, (unsigned int)mask2);
    ESP_LOGI(TAG, "Params: minSats=%d, maxSats=%d, minCno=%d", minSats, maxSats, minCno);

    ESP_LOGI(TAG, "AssistNow Status: Offline=%s, Autonomous=%s (AOP Cfg: 0x%02X)",
             assistNowOffline ? "ENABLED" : "DISABLED",
             assistNowAutonomous ? "ENABLED" : "DISABLED",
             aopCfg);
}

static void ubx_dispatch(gps_service_t *svc, uint8_t class, uint8_t id, uint8_t *payload)
{
    if (class == UBX_NAV_CLASS)
    {
        if (id == UBX_NAV_PVT)
            parse_nav_pvt(svc, payload);
        if (id == UBX_NAV_DOP)
            parse_nav_dop(svc, payload);

        if (id == UBX_NAV_SAT)
            parse_nav_sat(svc, payload);
    }

    if (class == UBX_CFG_CLASS)
    {
        if (id == UBX_CFG_NAV5)
            parse_cfg_nav5(svc, payload);
        if (id == UBX_CFG_NAVX5)
            parse_cfg_navx5(svc, payload);
    }

    if (class == UBX_ACK_CLASS)
        handle_ack(svc, payload, id);
}

static void gps_task(void *pvParameters)
{
    gps_service_t *svc = (gps_service_t *)pvParameters;

    uint8_t payload[UBX_MAX_PAYLOAD];

    ubx_state_t state = S_SYNC1;

    uint16_t len = 0;
    uint16_t counter = 0;

    uint8_t class, id;
    uint8_t cka, ckb;

    while (svc->is_running)
    {
        uint8_t b;

        int r = uart_read_bytes(svc->uart_port, &b, 1, pdMS_TO_TICKS(100));

        if (r <= 0)
            continue;

        switch (state)
        {
        case S_SYNC1:
            if (b == UBX_SYNC1)
                state = S_SYNC2;
            break;

        case S_SYNC2:
            if (b == UBX_SYNC2)
                state = S_CLASS;
            else if (b == UBX_SYNC1)
                state = S_SYNC2;
            else
                state = S_SYNC1;
            break;

        case S_CLASS:
            class = b;
            cka = b;
            ckb = cka;
            state = S_ID;
            break;

        case S_ID:
            id = b;
            cka += b;
            ckb += cka;
            state = S_LEN1;
            break;

        case S_LEN1:
            len = b;
            cka += b;
            ckb += cka;
            state = S_LEN2;
            break;

        case S_LEN2:
            len |= b << 8;
            cka += b;
            ckb += cka;
            counter = 0;

            if (len > UBX_MAX_PAYLOAD)
                state = S_SYNC1;
            else
                state = S_PAYLOAD;
            break;

        case S_PAYLOAD:
            payload[counter++] = b;
            cka += b;
            ckb += cka;

            if (counter >= len)
                state = S_CKA;
            break;

        case S_CKA:
            if (b == cka)
                state = S_CKB;
            else
                state = S_SYNC1;
            break;

        case S_CKB:
            if (b == ckb)
                ubx_dispatch(svc, class, id, payload);

            state = S_SYNC1;
            break;
        }
    }

    vTaskDelete(NULL);
}

static esp_err_t send_ubx(gps_service_t *svc, uint8_t class, uint8_t id, uint8_t *payload, uint16_t len)
{
    uint8_t header[6] = {UBX_SYNC1, UBX_SYNC2, class, id, len & 0xFF, len >> 8};

    uint8_t cka = 0, ckb = 0;

    for (int i = 2; i < 6; i++)
    {
        cka += header[i];
        ckb += cka;
    }

    for (int i = 0; i < len; i++)
    {
        cka += payload[i];
        ckb += cka;
    }

    uart_write_bytes(svc->uart_port, header, 6);

    if (len)
        uart_write_bytes(svc->uart_port, payload, len);

    uint8_t cs[2] = {cka, ckb};

    uart_write_bytes(svc->uart_port, cs, 2);

    return ESP_OK;
}

static esp_err_t send_ubx_wait_ack(gps_service_t *svc, uint8_t class, uint8_t id, uint8_t *payload, uint16_t len)
{
    xEventGroupClearBits(svc->ack_event, 3);

    send_ubx(svc, class, id, payload, len);

    EventBits_t r = xEventGroupWaitBits(
        svc->ack_event,
        3,
        pdTRUE,
        pdFALSE,
        pdMS_TO_TICKS(1000));

    if (r & 1)
        return ESP_OK;
    if (r & 2)
        return ESP_FAIL;

    return ESP_ERR_TIMEOUT;
}

esp_err_t gps_service_init(gps_service_t *service, const gps_config_t *config)
{
    ESP_RETURN_ON_FALSE(service, ESP_ERR_INVALID_ARG, TAG, "Service handle is null");
    ESP_RETURN_ON_FALSE(config, ESP_ERR_INVALID_ARG, TAG, "Config is null");

    service->uart_port = config->uart_port;
    service->config = *config;
    service->data_mutex = xSemaphoreCreateMutex();
    service->ack_event = xEventGroupCreate();
    service->is_running = true;

    ESP_LOGI(TAG, "Enabled GNSS systems: GPS=%d Galileo=%d GLONASS=%d BeiDou=%d",
             config->use_gps, config->use_galileo, config->use_glonass, config->use_beidou);

    // GNSS uyumluluk kontrolleri
    if (!is_gnss_config_valid(service))
    {
        ESP_LOGW(TAG, "Your GNSS combo is not compatible with NEO M8N. Try another combo");
    }

    uart_config_t uart_config = {
        .baud_rate = config->baud_rate,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    ESP_ERROR_CHECK(uart_param_config(service->uart_port, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(service->uart_port, config->tx_pin, config->rx_pin, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(service->uart_port, 256 * 2, 0, 0, NULL, 0));

    BaseType_t res = xTaskCreate(gps_task, "gps_task", 4096, service, 8, &service->task_handle);

    if (res != pdPASS) {
        service->is_running = false;
        return ESP_FAIL;
    }

    return ESP_OK;
}

esp_err_t gps_service_get_data(gps_service_t *service, gps_data_t *out_data)
{
    if (!service || !out_data)
        return ESP_ERR_INVALID_ARG;
    if (!xSemaphoreTake(service->data_mutex, pdMS_TO_TICKS(100)))
        return ESP_ERR_TIMEOUT;
    memcpy(out_data, &service->data, sizeof(gps_data_t));
    xSemaphoreGive(service->data_mutex);
    return ESP_OK;
}

esp_err_t gps_service_configure(gps_service_t *service, bool save_config)
{
    if (!service)
        return ESP_ERR_INVALID_ARG;

    // CFG-MSG
    const uint8_t cfg_msg[][3] = {
        {0xF0, 0x00, 0x00}, // GGA kapat
        {0xF0, 0x01, 0x00}, // GLL kapat
        {0xF0, 0x02, 0x00}, // GSA kapat
        {0xF0, 0x03, 0x00}, // GSV kapat
        {0xF0, 0x04, 0x00}, // RMC kapat
        {0xF0, 0x05, 0x00}, // VTG kapat
        {0x01, 0x07, 0x01}, // NAV-PVT aç
        {0x01, 0x04, 0x01}, // NAV-DOP aç
        {0x01, 0x35, 0x01}  // NAV-SAT aç
    };

    for (size_t i = 0; i < sizeof(cfg_msg) / sizeof(cfg_msg[0]); i++)
    {
        uint8_t *payload = (uint8_t *)cfg_msg[i];
        esp_err_t err = send_ubx_wait_ack(service, 0x06, 0x01, payload, 3);
        if (err != ESP_OK)
        {
            ESP_LOGW(TAG, "CFG-MSG command failed or no ACK. Error: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // CFG-INF
    {
        uint8_t payload[10] = {0};

        payload[0] = 0x01;

        payload[4] = 0x00; // ERROR mesajlarını kapat
        payload[5] = 0x00; // WARNING mesajlarını kapat
        payload[6] = 0x00; // NOTICE mesajlarını kapat
        payload[7] = 0x00; // TEST mesajlarını kapat
        payload[8] = 0x00; // DEBUG mesajlarını kapat
        payload[9] = 0x00;

        esp_err_t err = send_ubx_wait_ack(service, 0x06, 0x02, payload, sizeof(payload));
        if (err != ESP_OK)
        {
            ESP_LOGW(TAG, "CFG-INF command failed or no ACK. Error: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // CFG-RATE
    {
        uint16_t rate = service->config.update_rate_ms;
        uint8_t payload[6] = {
            rate & 0xFF, (rate >> 8) & 0xFF,
            0x01, 0x00,
            0x01, 0x00
        };
        esp_err_t err = send_ubx_wait_ack(service, 0x06, 0x08, payload, sizeof(payload));
        if (err != ESP_OK)
        {
            ESP_LOGW(TAG, "CFG-RATE command failed or no ACK. Error: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // CFG-NAV5
    {
        uint8_t payload[36] = {0};
        payload[0] = 0x01 | 0x02 | 0x04;
        payload[2] = service->config.dynamic_model;
        payload[3] = 0x03;
        payload[26] = service->config.min_elevation;
        esp_err_t err = send_ubx_wait_ack(service, 0x06, 0x24, payload, sizeof(payload));
        if (err != ESP_OK)
        {
            ESP_LOGW(TAG, "CFG-NAV5 command failed or no ACK. Error: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // CFG-ODO
    {
        uint8_t payload[20] = {0};

        payload[0] = 0x01;
        payload[1] = 0x00;

        payload[2] = 0x01;
        payload[3] = 0x00;

        payload[4] = 0x01;

        esp_err_t err = send_ubx_wait_ack(service, 0x06, 0x1E, payload, sizeof(payload));
        if (err != ESP_OK)
        {
            ESP_LOGW(TAG, "CFG-ODO command failed or no ACK. Error: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // CFG-GNSS
    {
        cfg_gnss cfg = {
            .msgVer = 0,
            .numTrkChHw = 32,
            .numTrkChUse = 24,
            .numConfigBlocks = 4,
            .blocks = {
                {0, 8, 16, 0, service->config.use_gps ? 0x01010001 : 0x01010000},     // GPS
                {6, 4, 10, 0, service->config.use_glonass ? 0x01010001 : 0x01010000}, // GLONASS
                {2, 4, 8, 0, service->config.use_galileo ? 0x01010001 : 0x01010000},  // Galileo
                {3, 0, 0, 0, service->config.use_beidou ? 0x01010001 : 0x01010000},   // BeiDou
            }};

        esp_err_t err = send_ubx_wait_ack(service, 0x06, 0x3E, (uint8_t *)&cfg, sizeof(cfg));
        if (err != ESP_OK)
        {
            ESP_LOGW(TAG, "CFG-GNSS command failed or no ACK. Error: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // CFG-PMS
    {
        uint8_t payload[8] = {
            0x00,
            0x01,
            0x00, 0x00,
            0x00, 0x00,
            0x00, 0x00};

        esp_err_t err = send_ubx_wait_ack(service, 0x06, 0x86, payload, sizeof(payload));
        if (err != ESP_OK)
        {
            ESP_LOGW(TAG, "CFG-PMS command failed or no ACK. Error: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // CFG-SBAS
    {
        uint8_t payload[8] = {
            0x01,
            0x03,
            0x03,
            0x00,
            0x00, 0x00, 0x00, 0x00};

        esp_err_t err = send_ubx_wait_ack(service, 0x06, 0x16, payload, sizeof(payload));
        if (err != ESP_OK)
        {
            ESP_LOGW(TAG, "CFG-SBAS command failed or no ACK. Error: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // CFG-NAVX5
    {
        uint8_t payload[40] = {0};

        payload[0] = 0x02;
        payload[1] = 0x00;
        payload[2] = 0x00;
        payload[3] = 0x40;

        payload[27] = 0x01;

        payload[30] = 0x64;
        payload[31] = 0x00;

        esp_err_t err = send_ubx_wait_ack(service, 0x06, 0x23, payload, sizeof(payload));
        if (err != ESP_OK)
        {
            ESP_LOGW(TAG, "CFG-NAVX5 command failed or no ACK. Error: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // CFG-ITFM
    {
        uint8_t payload[8] = {
            0x02, 0x00,
            0x00, 0x00,
            0x00, 0x00,
            0x00, 0x00};

        esp_err_t err = send_ubx_wait_ack(service, 0x06, 0x39, payload, sizeof(payload));
        if (err != ESP_OK)
        {
            ESP_LOGW(TAG, "CFG-ITFM command failed or no ACK. Error: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // CFG-CFG
    if (save_config)
    {
        uint8_t payload[13] = {
            0x00, 0x00, 0x00, 0x00,
            0xFF, 0xFF, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00,
            0x1F
        };
        esp_err_t err = send_ubx_wait_ack(service, 0x06, 0x09, payload, sizeof(payload));
        if (err != ESP_OK)
        {
            ESP_LOGW(TAG, "CFG-CFG save command failed or no ACK Error: %s", esp_err_to_name(err));
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    ESP_LOGI(TAG, "GPS configured successfully");
    return ESP_OK;
}

esp_err_t gps_service_set_power_save(gps_service_t *service, bool enable, uint32_t period_ms)
{
    if (!service)
        return ESP_ERR_INVALID_ARG;

    uint8_t payload[44] = {0};

    if (enable)
    {
        payload[0] = 0x01;
        payload[1] = 0x00;
        payload[2] = 0x01;
        payload[3] = 0x00;

        payload[4] = period_ms & 0xFF;
        payload[5] = (period_ms >> 8) & 0xFF;
        payload[6] = (period_ms >> 16) & 0xFF;
        payload[7] = (period_ms >> 24) & 0xFF;
    }
    else
    {
        payload[0] = 0x01;
        payload[1] = 0x00;
        payload[2] = 0x00;
        payload[3] = 0x00;
    }

    return send_ubx(service, 0x06, 0x3B, payload, sizeof(payload));
}

esp_err_t gps_service_set_update_rate(gps_service_t *service, uint16_t period_ms)
{
    if (!service)
        return ESP_ERR_INVALID_ARG;

    if (period_ms < 50)
        period_ms = 50;
    if (period_ms > 60000)
        period_ms = 60000;

    uint8_t payload[6];

    payload[0] = period_ms & 0xFF;
    payload[1] = (period_ms >> 8) & 0xFF;

    payload[2] = 0x01;
    payload[3] = 0x00;

    payload[4] = 0x01;
    payload[5] = 0x00;

    return send_ubx(service, 0x06, 0x08, payload, sizeof(payload));
}

esp_err_t gps_service_wait_for_fix(gps_service_t *service, uint32_t timeout_ms)
{
    if (!service)
        return ESP_ERR_INVALID_ARG;

    uint32_t elapsed = 0;
    const uint32_t interval = 200;
    gps_data_t data = {0};
    int last_progress = -1;
    uint32_t last_log_time = 0;

    ESP_LOGI(TAG, "Waiting for GPS fix (Timeout: %lu ms)...", (unsigned long)timeout_ms);

    while (elapsed < timeout_ms)
    {
        if (gps_service_get_data(service, &data) == ESP_OK)
        {
            if (data.fix_type >= GPS_FIX_2D && data.fix_type <= GPS_FIX_GNSS_DR)
            {
                ESP_LOGI(TAG, "GPS Fix acquired! Type: %d, Sats: %d", data.fix_type, data.satellites_visible);
                return ESP_OK;
            }

            int fix_progress = 0;

            if (data.time_valid)
                fix_progress += 20;

            int sat_contrib = data.satellites_visible * 15;
            if (sat_contrib > 60)
                sat_contrib = 60;
            fix_progress += sat_contrib;

            if (data.hdop > 0.0f)
            {
                float hdop_score = 0;
                if (data.hdop <= 2.0f)
                {
                    hdop_score = 20.0f;
                }
                else if (data.hdop < 25.0f)
                {
                    hdop_score = 20.0f * (25.0f - data.hdop) / 23.0f;
                }
                fix_progress += (int)hdop_score;
            }

            if (fix_progress > 99)
                fix_progress = 99;

            if (fix_progress != last_progress || (elapsed - last_log_time) >= 2500)
            {
                ESP_LOGI(TAG, "Fix Acquisition: %d%% | Sats: %d | HDOP: %.1f | Time: %s",
                         fix_progress, data.satellites_visible, data.hdop,
                         data.time_valid ? "OK" : "WAIT");
                last_progress = fix_progress;
                last_log_time = elapsed;
            }
        }

        vTaskDelay(pdMS_TO_TICKS(interval));
        elapsed += interval;
    }

    ESP_LOGW(TAG, "GPS fix timeout reached.");
    return ESP_ERR_TIMEOUT;
}

esp_err_t gps_service_deinit(gps_service_t *service)
{
    service->is_running = false;
    vTaskDelay(pdMS_TO_TICKS(200));
    uart_driver_delete(service->uart_port);
    vSemaphoreDelete(service->data_mutex);
    return ESP_OK;
}

bool is_gnss_config_valid(gps_service_t *service)
{
    uint8_t current_mask = 0;
    if (service->config.use_gps)
        current_mask |= (1 << 3); // Bit 3: GPS
    if (service->config.use_galileo)
        current_mask |= (1 << 2); // Bit 2: Galileo
    if (service->config.use_glonass)
        current_mask |= (1 << 1); // Bit 1: GLONASS
    if (service->config.use_beidou)
        current_mask |= (1 << 0); // Bit 0: BeiDou

    // GPS(8) | GAL(4) | GLO(2) | BDS(1)
    const uint8_t valid_combinations[] = {
        0b1100, // GPS + Galileo
        0b1110, // GPS + Galileo + GLONASS
        0b1101, // GPS + Galileo + BeiDou
        0b1010, // GPS + GLONASS
        0b1001, // GPS + BeiDou
        0b0110, // Galileo + GLONASS
        0b0101, // Galileo + BeiDou
        0b0011  // GLONASS + BeiDou
    };

    for (int i = 0; i < sizeof(valid_combinations); i++)
    {
        if (current_mask == valid_combinations[i])
        {
            return true;
        }
    }

    return false;
}

esp_err_t gps_service_query_config(gps_service_t *service, uint8_t class, uint8_t id)
{
    if (!service)
        return ESP_ERR_INVALID_ARG;
    return send_ubx(service, class, id, NULL, 0);
}