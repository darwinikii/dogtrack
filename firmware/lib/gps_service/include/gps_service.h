#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "driver/uart.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

typedef enum
{
    GPS_FIX_NONE = 0,
    GPS_FIX_DEAD_RECKONING = 1,
    GPS_FIX_2D = 2,
    GPS_FIX_3D = 3,
    GPS_FIX_GNSS_DR = 4,
    GPS_FIX_TIME_ONLY = 5
} gps_fix_type_t;

typedef struct
{
    uint32_t last_iTOW;

    uint16_t year;
    uint8_t month;
    uint8_t day;

    uint8_t hour;
    uint8_t min;
    uint8_t sec;

    bool time_valid;
    bool date_valid;

    gps_fix_type_t fix_type;
    bool fix_ok;

    uint8_t satellites_visible;
    uint8_t satellites_used;
    uint8_t satellites_strong;

    uint8_t gps_count;
    uint8_t glonass_count;
    uint8_t galileo_count;
    uint8_t beidou_count;

    double latitude;
    double longitude;

    double altitude;

    float horizontal_accuracy;
    float vertical_accuracy;

    float speed_kmph;

    float course_over_ground;

    uint16_t pdop;
    float hdop;
    float vdop;

    int64_t last_update_us;
} gps_data_t;

typedef struct
{

    uart_port_t uart_port;

    int tx_pin;
    int rx_pin;

    int baud_rate;

    uint16_t update_rate_ms;

    /*
    u-blox Dynamic Platform Models

    0 = Portable
    2 = Stationary
    3 = Pedestrian
    4 = Automotive
    5 = Sea
    6 = Airborne <1g
    */

    uint8_t dynamic_model;

    uint8_t min_elevation;

    bool use_gps;
    bool use_galileo;
    bool use_beidou;
    bool use_glonass;

} gps_config_t;

typedef struct
{
    uart_port_t uart_port;
    gps_data_t data;
    SemaphoreHandle_t data_mutex;
    EventGroupHandle_t ack_event;
    TaskHandle_t task_handle;
    bool is_running;
    gps_config_t config;
} gps_service_t;

/**
 * @brief Initialize GPS Service
 */
esp_err_t gps_service_init(gps_service_t *service, const gps_config_t *config);

/**
 * @brief Get latest GPS data (thread-safe)
 */
esp_err_t gps_service_get_data(gps_service_t *service, gps_data_t *out_data);

/**
 * @brief Send UBX configuration to GPS module
 */
esp_err_t gps_service_configure(gps_service_t *service, bool save_config);

/**
 * @brief Query a UBX configuration from the module
 * @param class UBX Class (e.g. 0x06 for CFG)
 * @param id UBX ID (e.g. 0x24 for NAV5)
 */
esp_err_t gps_service_query_config(gps_service_t *service, uint8_t class, uint8_t id);

/**
 * @brief Set GPS power mode
 */
esp_err_t gps_service_set_power_save(gps_service_t *service, bool enable, uint32_t period_ms);

/**
 * @brief Set GPS update period
 */
esp_err_t gps_service_set_update_rate(gps_service_t *service, uint16_t period_ms);

/**
 * @brief Wait for GPS to get a valid fix
 */
esp_err_t gps_service_wait_for_fix(gps_service_t *service, uint32_t timeout_ms);

/**
 * @brief Synchronize system clock with GPS UTC time
 */
esp_err_t gps_service_sync_system_time(gps_service_t *service);

/**
 * @brief Deinitialize GPS Service
 */
esp_err_t gps_service_deinit(gps_service_t *service);

bool is_gnss_config_valid(gps_service_t *service);
