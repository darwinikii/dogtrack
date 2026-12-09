#pragma once

#include "esp_err.h"
#include "driver/gpio.h"
#include "hal/adc_types.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

typedef enum {
    BATTERY_EVENT_LOW = 1,
    BATTERY_EVENT_CRITICAL = 2
} battery_event_t;

typedef enum {
    BATTERY_STATE_NORMAL = 0,
    BATTERY_STATE_LOW = 1,
    BATTERY_STATE_CRITICAL = 2
} battery_state_t;

/**
 * @brief Battery Service Callback for events
 */
typedef void (*battery_event_cb_t)(battery_event_t event, uint16_t vbat_mv, void *user_data);

/**
 * @brief Battery Service Configuration Structure
 */
typedef struct {
    gpio_num_t set_pin;             /*!< CD4027 SET pin to turn on voltage divider */
    gpio_num_t reset_pin;           /*!< CD4027 RESET pin to turn off voltage divider */
    gpio_num_t read_pin;            /*!< GPIO pin connected to ADC for battery measurement */
    float divider_ratio;            /*!< Voltage divider multiplier (e.g. 2.0f for equal resistors) */
    bool use_cd4027_compensation;   /*!< Enable CD4027 non-linear compensation for 10k/22k divider */
    uint16_t low_threshold_mv;      /*!< Low battery event threshold in mV */
    uint16_t critical_threshold_mv; /*!< Critical battery event threshold in mV */
    battery_event_cb_t on_event;    /*!< Event callback function */
    void *user_data;                /*!< User data passed to callback */
} battery_service_config_t;

/**
 * @brief Battery Service Context Structure
 */
typedef struct {
    battery_service_config_t config;
    adc_oneshot_unit_handle_t adc_handle;
    adc_cali_handle_t cali_handle;
    bool cali_enabled;
    adc_unit_t adc_unit;
    adc_channel_t adc_channel;
    battery_state_t state;
    uint16_t last_vbat_mv;
    SemaphoreHandle_t mutex;
    bool is_initialized;
} battery_service_t;

/**
 * @brief Initialize the Battery Service
 * 
 * @param service Pointer to service structure
 * @param config Pointer to configuration structure
 * @return esp_err_t ESP_OK on success, appropriate error code on failure
 */
esp_err_t battery_service_init(battery_service_t *service, const battery_service_config_t *config);

/**
 * @brief Read the current battery voltage
 * 
 * This function triggers the CD4027 flip-flop to connect the voltage divider,
 * performs ADC measurements with calibration, disables the voltage divider,
 * updates the internal state, and triggers callbacks if state transitions occur.
 * 
 * @param service Pointer to service structure
 * @param out_vbat_mv Pointer to store the measured voltage in millivolts
 * @return esp_err_t ESP_OK on success
 */
esp_err_t battery_service_read(battery_service_t *service, uint16_t *out_vbat_mv);

/**
 * @brief Deinitialize the Battery Service
 * 
 * @param service Pointer to service structure
 * @return esp_err_t ESP_OK on success
 */
esp_err_t battery_service_deinit(battery_service_t *service);

/**
 * @brief Get the last measured battery voltage
 * 
 * @param service Pointer to service structure
 * @return uint16_t Last battery voltage in mV
 */
uint16_t battery_service_get_last_voltage(battery_service_t *service);

/**
 * @brief Get the current battery state (NORMAL, LOW, CRITICAL)
 * 
 * @param service Pointer to service structure
 * @return battery_state_t Current state
 */
battery_state_t battery_service_get_state(battery_service_t *service);
