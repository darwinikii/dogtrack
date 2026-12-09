#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "esp_vfs_dev.h"
#include "driver/uart.h"

#include "pins.h"
#include "imu_service.h"
#include "lora_service.h"
#include "gps_service.h"
#include "dog_state_service.h"
#include "rgb_controller.h"
#include "telemetry_service.h"
#include "buzzer_service.h"
#include "battery_service.h"

static const char *TAG = "COLLAR_MAIN";

// GPS Bridge Mode: u-center bağlantısı için bu satırı yorumdan çıkarın.
// #define GPS_BRIDGE_MODE

// --- Service Handles ---
static imu_service_t imu_svc;
static lora_service_t lora_svc;
static gps_service_t gps_svc;
static dog_state_service_t dog_state_svc;
static rgb_controller_handle_t led_handle;
static telemetry_service_t telemetry_svc;
static battery_service_t battery_svc;

/**
 * @brief Telemetry Job: Sends GPS data to Terminal
 */
static void telemetry_job_gps(void *ctx)
{
    telemetry_ctx_t *t_ctx = (telemetry_ctx_t *)ctx;
    gps_data_t gps_data;

    if (gps_service_get_data(t_ctx->gps, &gps_data) == ESP_OK && gps_data.fix_type >= GPS_FIX_2D)
    {
        packet_descriptor_t pkt = {
            .type = PKT_GPS_FULL,
            .priority = PRI_HIGH,
            .mergeable = true,
            .payload_len = sizeof(pkt_gps_full_t)};

        pkt_gps_full_t payload = {
            .lat = (int32_t)(gps_data.latitude * 10000000),
            .lon = (int32_t)(gps_data.longitude * 10000000),
            .alt = (int32_t)(gps_data.altitude * 100),
            .speed = (uint16_t)(gps_data.speed_kmph * 100),
            .heading_deg = (uint16_t)gps_data.course_over_ground,
            .sats = gps_data.satellites_used,
            .hdop = (uint8_t)(gps_data.hdop * 10)};
        memcpy(pkt.payload, &payload, sizeof(payload));
        lora_service_send_packet(t_ctx->lora, &pkt);

        ESP_LOGI(TAG, "TELEMETRY: GPS data added queue");
    }
}

/**
 * @brief Telemetry Job: Sends System Status (Uptime, etc.)
 */
static void telemetry_job_sys_status(void *ctx)
{
    telemetry_ctx_t *t_ctx = (telemetry_ctx_t *)ctx;
    imu_data_t imu_data;
    int8_t temp = 25; // fallback

    if (imu_service_get_data(t_ctx->imu, &imu_data) == ESP_OK)
    {
        temp = (int8_t)imu_data.temperature;
    }

    packet_descriptor_t pkt = {
        .type = PKT_SYS_STATUS,
        .priority = PRI_NORMAL,
        .mergeable = true,
        .payload_len = sizeof(pkt_sys_status_t)};

    pkt_sys_status_t payload = {
        .uptime_s = (uint32_t)(esp_timer_get_time() / 1000000),
        .temp_c = temp,
        .reset_reason = (uint8_t)esp_reset_reason()};
    memcpy(pkt.payload, &payload, sizeof(payload));
    lora_service_send_packet(t_ctx->lora, &pkt);

    ESP_LOGI(TAG, "TELEMETRY: System Status data added queue (Temp: %d C)", temp);
}

/**
 * @brief Telemetry Job: Sends Battery Status
 */
static void telemetry_job_power_status(void *ctx)
{
    telemetry_ctx_t *t_ctx = (telemetry_ctx_t *)ctx;
    uint16_t vbat_mv = 0;

    if (battery_service_read(t_ctx->battery, &vbat_mv) == ESP_OK)
    {
        packet_descriptor_t pkt = {
            .type = PKT_POWER_STATUS,
            .priority = PRI_NORMAL,
            .mergeable = true,
            .payload_len = sizeof(pkt_power_status_t)};

        pkt_power_status_t payload = {
            .vbat = vbat_mv};
        memcpy(pkt.payload, &payload, sizeof(payload));
        lora_service_send_packet(t_ctx->lora, &pkt);

        ESP_LOGI(TAG, "TELEMETRY: Battery Status added to queue (%u mV)", vbat_mv);
    }
    else
    {
        ESP_LOGE(TAG, "TELEMETRY: Failed to read battery voltage");
    }
}

/**
 * @brief Telemetry Job: Sync system time with GPS
 */
static void telemetry_job_sync_time(void *ctx)
{
    telemetry_ctx_t *t_ctx = (telemetry_ctx_t *)ctx;
    gps_service_sync_system_time(t_ctx->gps);

    ESP_LOGI(TAG, "TELEMETRY: Clock sync with GPS");
}

/**
 * @brief Dog State Change Callback
 * Sends a LoRa packet when the dog behavior state changes.
 */
static void on_dog_state_changed(dog_state_t new_state, void *user_data)
{
    ESP_LOGI(TAG, "DOG STATE CHANGED: %s", dog_state_service_get_state_str(new_state));

    packet_descriptor_t pkt = {
        .type = PKT_MOTION_STATE,
        .priority = PRI_HIGH,
        .payload_len = sizeof(pkt_motion_state_t),
        .mergeable = true};

    pkt_motion_state_t payload = {.state = (uint8_t)new_state};
    memcpy(pkt.payload, &payload, sizeof(payload));

    lora_service_send_packet(&lora_svc, &pkt);
}

/**
 * @brief Battery Event Callback
 * Sends a LoRa packet immediately when a battery alert (low/critical) is triggered.
 */
static void on_battery_event(battery_event_t event, uint16_t vbat_mv, void *user_data)
{
    power_event_type_t pwr_evt = (event == BATTERY_EVENT_CRITICAL) ? PWR_EVT_CRITICAL : PWR_EVT_LOW;

    ESP_LOGW(TAG, "BATTERY EVENT: %s, Voltage: %u mV",
             (event == BATTERY_EVENT_CRITICAL) ? "CRITICAL" : "LOW", vbat_mv);

    packet_descriptor_t pkt = {
        .type = PKT_POWER_EVENT,
        .priority = PRI_CRITICAL, // High priority for battery alerts
        .payload_len = sizeof(pkt_power_event_t),
        .mergeable = false};

    pkt_power_event_t payload = {
        .event = (uint8_t)pwr_evt,
        .vbat = vbat_mv};
    memcpy(pkt.payload, &payload, sizeof(payload));

    lora_service_send_packet(&lora_svc, &pkt);
}

#ifdef GPS_BRIDGE_MODE
/**
 * @brief GPS Bridge Task (Passthrough)
 * UART0 (PC) ile GPS UART portu arasında çift yönlü veri aktarımı yapar.
 */
static void gps_bridge_task(void *pv)
{
    uint8_t *data = (uint8_t *)malloc(1024);
    if (!data)
        return;

    while (1)
    {
        // GPS -> PC
        int len = uart_read_bytes(GPS_UART_PORT, data, 1024, pdMS_TO_TICKS(10));
        if (len > 0)
        {
            uart_write_bytes(UART_NUM_0, data, len);
        }

        // PC -> GPS
        len = uart_read_bytes(UART_NUM_0, data, 1024, pdMS_TO_TICKS(10));
        if (len > 0)
        {
            uart_write_bytes(GPS_UART_PORT, data, len);
        }

        vTaskDelay(1);
    }
}
#endif

/**
 * @brief LoRa Data Callback
 * Match the signature in lora_service.h
 */
static void on_lora_data(packet_header_t *header, uint8_t *payload, size_t len, int8_t rssi, int64_t receive_us)
{
    ESP_LOGI(TAG, "LoRa RX: type=%d, seq=%u, rssi=%d", header->type, header->seq, rssi);

    if (header->type == PKT_PING)
    {
        ESP_LOGI(TAG, "Ping received, sending Pong...");
        pkt_ping_t ping_payload;
        memcpy(&ping_payload, payload, sizeof(pkt_ping_t));

        pkt_pong_t pong_payload = {
            .timestamp = ping_payload.timestamp,
            .process_ms = (uint8_t)(esp_timer_get_time() - receive_us)};

        packet_descriptor_t pong_packet = {
            .type = PKT_PONG,
            .header_flags = 0 | FLAG_ACK_REQUIRED,
            .priority = PRI_IMMEDIATE,
            .payload_len = sizeof(pong_payload),
            .mergeable = false};
        memcpy(pong_packet.payload, &pong_payload, sizeof(pkt_pong_t));

        lora_service_send_packet(&lora_svc, &pong_packet);
    }
}

void app_main(void)
{
#ifdef GPS_BRIDGE_MODE
    esp_log_level_set("*", ESP_LOG_NONE);

    if (rgb_controller_init(RGB_LED_PIN, &led_handle) == ESP_OK)
    {
        rgb_controller_set_color_rgb(led_handle, 0, 0, 255);
    }

    uart_config_t pc_uart_cfg = {
        .baud_rate = 9600,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    uart_param_config(UART_NUM_0, &pc_uart_cfg);
    uart_driver_install(UART_NUM_0, 1024 * 2, 1024 * 2, 0, NULL, 0);

    uart_config_t gps_uart_cfg = {
        .baud_rate = 9600,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    uart_param_config(GPS_UART_PORT, &gps_uart_cfg);
    uart_set_pin(GPS_UART_PORT, GPS_TX_PIN, GPS_RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    uart_driver_install(GPS_UART_PORT, 1024 * 2, 1024 * 2, 0, NULL, 0);

    xTaskCreate(gps_bridge_task, "gps_bridge", 4096, NULL, 10, NULL);

    while (1)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
#endif
    ESP_LOGI(TAG, "Starting DogTrack Collar (ESP32-S3)...");

    ESP_LOGI(TAG, "Initializing Buzzer Service...");
    if (buzzer_service_init(BUZZER_PIN) == ESP_OK)
    {
        buzzer_service_play(BUZZER_MELODY_STARTUP);
    }

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    if (rgb_controller_init(RGB_LED_PIN, &led_handle) == ESP_OK)
    {
        rgb_controller_set_color_rgb(led_handle, 255, 165, 0);
    }

    imu_service_config_t imu_cfg = {
        .i2c_port = I2C_PORT,
        .sda_pin = I2C_SDA_PIN,
        .scl_pin = I2C_SCL_PIN,
        .i2c_speed_hz = 400000,
        .addresses = {
            .accelerometer = 0x68, // MPU6050
            .gyroscope = 0x68,     // MPU6050
            .compass = 0x1E},      // HMC5883L/QMC5883 (Auto-detect logic overrides if 0x0D)
        .task_rate_hz = 100,
        .mag_rate_divider = 7,
        .enable_debug_print = true};

    bool imu_ready = (imu_service_init(&imu_svc, &imu_cfg) == ESP_OK);
    if (imu_ready)
    {
        imu_service_load_calibration(&imu_svc);
        ESP_LOGI(TAG, "IMU Service started.");
    }

    lora_service_config_t lora_cfg = {
        .uart = LORA_UART_PORT,
        .tx_pin = LORA_TX_PIN,
        .rx_pin = LORA_RX_PIN,
        .aux_pin = LORA_AUX_PIN,
        .m0_pin = LORA_M0_PIN,
        .m1_pin = LORA_M1_PIN,
        .tx_mode = LORA_MODE_NORMAL,
        .rx_mode = LORA_MODE_WOR_RX,
        .enable_rssi = true,
        .on_data_received = on_lora_data};

    bool lora_ready = (lora_service_init(&lora_svc, &lora_cfg) == ESP_OK);
    if (lora_ready)
    {
        ESP_LOGI(TAG, "LoRa Service started.");
    }

    gps_config_t gps_cfg = {
        .uart_port = GPS_UART_PORT,
        .tx_pin = GPS_TX_PIN,
        .rx_pin = GPS_RX_PIN,
        .baud_rate = 9600,
        .update_rate_ms = 1000,
        .dynamic_model = 0,
        .min_elevation = 5,
        .use_gps = true,
        .use_galileo = true,
        .use_glonass = true,
        .use_beidou = false,
    };

    bool gps_ready = (gps_service_init(&gps_svc, &gps_cfg) == ESP_OK);
    if (gps_ready)
    {
        // gps_service_configure(&gps_svc, true);
        ESP_LOGI(TAG, "GPS Service started. Waiting for fix...");

        gps_service_wait_for_fix(&gps_svc, 30000);
    }

    dog_state_config_t dog_cfg = {
        .walk_speed_threshold = 1.0f,
        .run_speed_threshold = 3.0f,

        .still_tolerance_ms = 500,

        .motion_energy_still_threshold = 20.0f,
        .gyro_mean_still_threshold = 20.0f,
        .jerk_still_threshold = 2.0f,

        .pointing_gyro_threshold = 10.0f,
        .pointing_jerk_threshold = 1.0f,
        .pointing_orientation_var_threshold = 1.0f,

        .walk_motion_threshold = 100.0f,
        .run_motion_threshold = 500.0f,

        .pointing_confirm_ms = 2500,
        .state_min_duration_ms = 1000,
        .task_rate_hz = 5,
        .task_priority = 5,
        .on_state_change = on_dog_state_changed,
        .user_data = NULL};

    bool dog_state_ready = (dog_state_service_init(&dog_state_svc, &gps_svc, &imu_svc, &dog_cfg) == ESP_OK);
    if (dog_state_ready)
    {
        dog_state_service_start_task(&dog_state_svc);
        ESP_LOGI(TAG, "Dog State Service started.");
    }

    battery_service_config_t battery_cfg = {
        .set_pin = CD4027_SET_PIN,
        .reset_pin = CD4027_RESET_PIN,
        .read_pin = VOLTAGE_READ_PIN,
        .divider_ratio = 1.4545f,
        .use_cd4027_compensation = false,
        .low_threshold_mv = 3500,
        .critical_threshold_mv = 3300,
        .on_event = on_battery_event,
        .user_data = NULL};

    bool battery_ready = (battery_service_init(&battery_svc, &battery_cfg) == ESP_OK);
    if (battery_ready)
    {
        ESP_LOGI(TAG, "Battery Service started.");
    }

    if (imu_ready && lora_ready && gps_ready && dog_state_ready && battery_ready)
    {
        rgb_controller_set_color_rgb(led_handle, 0, 255, 0);
        ESP_LOGI(TAG, "System initialization complete.");

        ESP_LOGI(TAG, "Initialized Services: [IMU] [LoRa] [GPS] [Dog State] [Battery]");
        // --- Start Telemetry Service ---
        static telemetry_job_t telemetry_jobs[] = {
            {"GPS_SEND", 5000, telemetry_job_gps, 0, false},
            {"SYS_STATUS", 30000, telemetry_job_sys_status, 0, false},
            {"BATTERY_STATUS", 6000, telemetry_job_power_status, 0, true},
            {"TIME_SYNC", 3600000, telemetry_job_sync_time, 0, false}};

        telemetry_ctx_t tel_ctx = {
            .lora = &lora_svc,
            .gps = &gps_svc,
            .imu = &imu_svc,
            .battery = &battery_svc};

        telemetry_service_init(&telemetry_svc, &tel_ctx, telemetry_jobs, sizeof(telemetry_jobs) / sizeof(telemetry_job_t));
    }
    else
    {
        rgb_controller_set_color_rgb(led_handle, 255, 0, 0);
        ESP_LOGE(TAG, "System initialization FAILED!");
    ESP_LOGE(TAG, "Service Status -> IMU: %s | LoRa: %s | GPS: %s | Dog State: %s | Battery: %s",
             imu_ready ? "OK" : "FAIL",
             lora_ready ? "OK" : "FAIL",
             gps_ready ? "OK" : "FAIL",
             dog_state_ready ? "OK" : "FAIL",
             battery_ready ? "OK" : "FAIL");
    }

    imu_data_t imu_data;
    gps_data_t gps_data;
    char gps_info[64];

    static bool gps_fix_melody_played = false;

    while (1)
    {
        if (gps_ready && gps_service_get_data(&gps_svc, &gps_data) == ESP_OK)
        {
            if (gps_data.fix_type >= GPS_FIX_2D)
            {
                if (!gps_fix_melody_played)
                {
                    gps_fix_melody_played = true;
                    ESP_LOGI(TAG, "GPS Fix acquired! Playing success melody...");
                    buzzer_service_play_async(BUZZER_MELODY_GPS_FIX);
                }
                snprintf(gps_info, sizeof(gps_info), "FIX:%dD SAT:%02d SPD:%4.1f L:%.5f,%.5f",
                         gps_data.fix_type, gps_data.satellites_used, gps_data.speed_kmph,
                         gps_data.latitude, gps_data.longitude);
            }
            else
            {
                snprintf(gps_info, sizeof(gps_info), "NO FIX  SAT:%02d", gps_data.satellites_used);
            }
        }
        else
        {
            snprintf(gps_info, sizeof(gps_info), "GPS:OFF");
        }

        vTaskDelay(pdMS_TO_TICKS(1000));
        uint16_t vbat_mv = 0;

        //battery_service_read(&battery_svc, &vbat_mv);
        lora_service_print_module_info(&lora_svc);
    }
}
