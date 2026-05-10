#pragma once

#include "esp_err.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "lora_protocol.h"

#define AUX_EVENT_NONE    0
#define AUX_EVENT_RISING  1
#define AUX_EVENT_FALLING 2

typedef enum {
    LORA_MODE_NORMAL = 0,
    LORA_MODE_WOR_TX = 1,
    LORA_MODE_WOR_RX = 2,
    LORA_MODE_SLEEP  = 3
} lora_mode_t;

/* RSSI result ----------------------------------------------------------- */
typedef struct {
    int8_t ambient_dbm;      /* current channel noise  = -(256 - raw) */
    int8_t last_packet_dbm;  /* RSSI of most recent received packet    */
} e220_rssi_t;

typedef struct {
    uart_port_t uart_port;
    gpio_num_t aux_pin;
    gpio_num_t m0_pin;
    gpio_num_t m1_pin;
    lora_mode_t current_mode;
    lora_mode_t tx_mode;
    lora_mode_t rx_mode;

    volatile uint8_t aux_event;
    TaskHandle_t task_handle;

    SemaphoreHandle_t mutex;
} lora_e220_t;

esp_err_t lora_e220_init(lora_e220_t *dev, uart_port_t uart, int tx_io, int rx_io, int aux_io, int m0_io, int m1_io, lora_mode_t tx_mode, lora_mode_t rx_mode);
esp_err_t lora_e220_wait_aux(lora_e220_t *dev, int expected_level, uint32_t timeout_ms);
esp_err_t lora_e220_set_mode(lora_e220_t *dev, lora_mode_t mode);
esp_err_t lora_e220_send(lora_e220_t *dev, const uint8_t *data, size_t len);
esp_err_t lora_e220_receive(lora_e220_t *dev, uint8_t *data, size_t max_len, size_t *out_len, uint32_t timeout_ms);
bool lora_e220_is_idle(lora_e220_t *dev);

/**
 * @brief  Read ambient-noise RSSI and last-packet RSSI.
 *         Requires RSSI ambient-noise to be enabled in REG1 first.
 *         Works in NORMAL or WOR_TX mode (not SLEEP).
 */
esp_err_t lora_e220_get_rssi(lora_e220_t *dev, e220_rssi_t *rssi);
esp_err_t lora_e220_get_configuration(lora_e220_t *dev, e220_configuration_t *cfg);
esp_err_t lora_e220_set_configuration(lora_e220_t *dev, e220_configuration_t *cfg, bool save);
esp_err_t lora_e220_get_module_info(lora_e220_t *dev, e220_module_info_t *info);

/* --- Description Helpers --- */
const char* lora_e220_get_parity_desc(uint8_t p);
const char* lora_e220_get_baud_desc(uint8_t b);
const char* lora_e220_get_air_rate_desc(uint8_t a);
const char* lora_e220_get_power_desc(uint8_t p);
const char* lora_e220_get_wor_desc(uint8_t w);
const char* lora_e220_get_sub_packet_desc(uint8_t s);

