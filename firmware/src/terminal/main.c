#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "pins.h"
#include "rgb_controller.h"
#include "lora_service.h"
#include "ble_service.h"

static const char *TAG = "TERMINAL_MAIN";

// Global instances for services
static lora_service_t lora_svc;
static rgb_controller_handle_t rgb_h;

// Callback placeholders
static void ble_on_connect() {
    ESP_LOGI("BLE", "Connected");
}

static void ble_on_disconnect() {
    ESP_LOGI("BLE", "Disconnected");
}

/**
 * @brief Callback for data received from LoRa
 */
static void on_lora_data_received(packet_header_t *header, uint8_t *payload, size_t len, int8_t rssi, int64_t receive_us) {
    if (rgb_h) rgb_controller_set_color_rgb(rgb_h, 0, 255, 0);

    ESP_LOGI(TAG, "LoRa Data Received: type=%02X, len=%d, rssi=%d", header->type, (int)len, rssi);
    
    ble_service_send_packet(header->type, header->seq, header->flags, rssi, payload, (uint8_t)len);

    switch (header->type) {
        case PKT_GPS_PART:
            // TODO: gpsHistory
            break;
        default:
            break;
    }

    if (rgb_h) {
        vTaskDelay(pdMS_TO_TICKS(50));
        rgb_controller_set_color_rgb(rgb_h, 0, 0, 0);
    }
}

/**
 * @brief Callback for data received from BLE
 * Expects data in packet_descriptor_t format (packed)
 */
static void on_ble_write(uint8_t *data, uint16_t len) {
    if (len < 9) {
        ESP_LOGW(TAG, "BLE data too short: %u bytes", len);
        return;
    }

    packet_descriptor_t desc;
    memset(&desc, 0, sizeof(packet_descriptor_t));

    uint16_t to_copy = (len < sizeof(packet_descriptor_t)) ? len : sizeof(packet_descriptor_t);
    memcpy(&desc, data, to_copy);

    uint8_t max_possible_payload = (to_copy > 9) ? (to_copy - 9) : 0;
    if (desc.payload_len > max_possible_payload) {
        desc.payload_len = max_possible_payload;
    }

    ESP_LOGI(TAG, "BLE Received: type=%d, pri=%d, ts=%u, len=%d", 
             desc.type, desc.priority, (unsigned int)desc.timestamp, desc.payload_len);

    if (desc.payload_len > MAX_PAYLOAD_SIZE) {
        ESP_LOGE(TAG, "Invalid payload length: %d", desc.payload_len);
        return;
    }

    esp_err_t err = lora_service_send_packet(&lora_svc, &desc);

    if (err == ESP_OK) {
        ESP_LOGI(TAG, "BLE packet queued for LoRa");
    } else {
        ESP_LOGE(TAG, "Failed to queue LoRa packet: %s", esp_err_to_name(err));
    }
}

void app_main(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_LOGI(TAG, "Starting DogTrack Terminal...");

    if (rgb_controller_init(RGB_LED_PIN, &rgb_h) == ESP_OK) {
        rgb_controller_set_brightness(rgb_h, 64);
        rgb_controller_set_color_rgb(rgb_h, 0, 0, 0);
    }

    ble_service_config_t ble_cfg = {
        .device_name = "ESP32-DogTrack",
        .on_connect = ble_on_connect,
        .on_disconnect = ble_on_disconnect,
        .on_write = on_ble_write
    };
    bool bleOk = (ble_service_init(&ble_cfg) == ESP_OK);

    lora_service_config_t lora_cfg = {
        .uart = LORA_UART_PORT,
        .tx_pin = LORA_TX_PIN,
        .rx_pin = LORA_RX_PIN,
        .aux_pin = LORA_AUX_PIN,
        .m0_pin = LORA_M0_PIN,
        .m1_pin = LORA_M1_PIN,
        .on_data_received = on_lora_data_received,
        .enable_rssi = true,
        .tx_mode = LORA_MODE_WOR_TX,
        .rx_mode = LORA_MODE_NORMAL
    };
    bool loraOk = (lora_service_init(&lora_svc, &lora_cfg) == ESP_OK);
    
    if (bleOk && loraOk) {
        ESP_LOGI(TAG, "All services initialized successfully.");
    } else {
        ESP_LOGE(TAG, "Error initializing services! BLE: %d, LoRa: %d", bleOk, loraOk);
    }

    lora_service_print_module_info(&lora_svc);

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        ESP_LOGI(TAG, "System Alive...");
    }
}
