#pragma once

#include "esp_err.h"
#include "gps_service.h"
#include "imu_service.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/**
 * @brief Dog behavior states
 * Matches PKT_MOTION_STATE payload values
 */
typedef enum
{
    DOG_STATE_UNKNOWN = 0,
    DOG_STATE_STOPPED = 1,
    DOG_STATE_WALKING = 2,
    DOG_STATE_RUNNING = 3,
    DOG_STATE_POINTING = 4,
} dog_state_t;

/**
 * @brief Callback type for dog state changes
 */
typedef void (*dog_state_callback_t)(dog_state_t new_state, void *user_data);

/**
 * @brief Configuration for the Dog State Service
 */
typedef struct
{
    float walk_speed_threshold;
    float run_speed_threshold;

    uint32_t still_tolerance_ms;

    float motion_energy_still_threshold;
    float gyro_mean_still_threshold;
    float jerk_still_threshold;

    float pointing_gyro_threshold;
    float pointing_jerk_threshold;
    float pointing_orientation_var_threshold;

    float walk_motion_threshold;
    float run_motion_threshold;

    uint32_t state_min_duration_ms;
    uint32_t pointing_confirm_ms;

    uint32_t task_rate_hz; 
    uint32_t task_priority;

    dog_state_callback_t on_state_change;
    void *user_data;
} dog_state_config_t;

/**
 * @brief Dog State Service handle
 */
typedef struct
{
    gps_service_t *gps;
    imu_service_t *imu;
    dog_state_config_t config;

    dog_state_t current_state;
    int64_t last_state_change_us;

    dog_state_t candidate_state;
    int64_t candidate_state_start_us;
    int64_t last_still_detect_us;
    int64_t still_start_us;

    TaskHandle_t task_handle;
    bool is_initialized;
    bool is_running;
} dog_state_service_t;

/**
 * @brief Initialize the Dog State Service
 *
 * @param service Handle to the service
 * @param gps Handle to initialized GPS service
 * @param imu Handle to initialized IMU service
 * @param config Service configuration and thresholds
 * @return esp_err_t ESP_OK on success
 */
esp_err_t dog_state_service_init(dog_state_service_t *service, gps_service_t *gps, imu_service_t *imu, const dog_state_config_t *config);

/**
 * @brief Start the Dog State Service background task
 *
 * @param service Handle to the service
 * @return esp_err_t ESP_OK on success
 */
esp_err_t dog_state_service_start_task(dog_state_service_t *service);

/**
 * @brief Stop the Dog State Service background task
 *
 * @param service Handle to the service
 * @return esp_err_t ESP_OK on success
 */
esp_err_t dog_state_service_stop_task(dog_state_service_t *service);

/**
 * @brief Update the internal state machine based on latest sensor data
 * Should be called periodically (e.g., 1-5Hz)
 *
 * @param service Handle to the service
 * @return esp_err_t ESP_OK on success
 */
esp_err_t dog_state_service_update(dog_state_service_t *service);

/**
 * @brief Get the currently confirmed dog state
 */
dog_state_t dog_state_service_get_state(dog_state_service_t *service);

/**
 * @brief Get the duration of the current state in milliseconds
 */
uint32_t dog_state_service_get_duration_ms(dog_state_service_t *service);

/**
 * @brief Helper to get string representation of a state
 */
const char *dog_state_service_get_state_str(dog_state_t state);
