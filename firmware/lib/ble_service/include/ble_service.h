#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stdbool.h>

typedef void (*ble_on_connect_t)(void);
typedef void (*ble_on_disconnect_t)(void);
typedef void (*ble_on_write_t)(uint8_t *data, uint16_t len);

typedef struct {
    const char *device_name;
    ble_on_connect_t on_connect;
    ble_on_disconnect_t on_disconnect;
    ble_on_write_t on_write;
} ble_service_config_t;

/**
 * @brief Initialize BLE service
 */
esp_err_t ble_service_init(const ble_service_config_t *config);

/**
 * @brief Send a packet over BLE notify characteristic
 */
esp_err_t ble_service_send_packet(uint8_t type, uint16_t seq, uint8_t flags, int8_t rssi, uint8_t *payload, uint8_t len);

/**
 * @brief Check if a device is connected
 */
bool ble_service_is_connected(void);
