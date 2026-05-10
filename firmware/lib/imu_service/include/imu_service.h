#pragma once

#include "esp_err.h"
#include "driver/i2c.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "madgwick_ahrs.h"

#define IMU_WINDOW_SIZE 20

typedef struct
{
    float x, y, z;
} vector3_t;

typedef struct
{
    uint8_t window_size;
    uint8_t current_index;
    uint8_t count;
    vector3_t *buffer;
} imu_window_t;

typedef struct
{
    uint8_t accelerometer;
    uint8_t gyroscope;
    uint8_t compass;
} imu_addresses_t;

typedef struct
{
    i2c_port_t i2c_port;
    int sda_pin;
    int scl_pin;
    uint32_t i2c_speed_hz;
    imu_addresses_t addresses;
    uint32_t task_rate_hz;
    uint32_t mag_rate_divider;
} imu_service_config_t;

typedef struct
{
    float roll;
    float pitch;
    float yaw;
    vector3_t accel;
    vector3_t gyro;
    vector3_t mag;
    uint32_t timestamp_ms;
} imu_data_t;

typedef enum {
    AXIS_X   = (1 << 0),
    AXIS_Y   = (1 << 1),
    AXIS_Z   = (1 << 2),
    AXIS_ALL = (AXIS_X | AXIS_Y | AXIS_Z)
} imu_axis_t;

typedef struct imu_service_t
{
    imu_service_config_t config;
    madgwick_handle_t filter;

    imu_window_t accel_window;
    imu_window_t gyro_window;
    imu_window_t mag_window;
    imu_window_t orientation_window;
    imu_window_t jerk_window;

    vector3_t prev_accel;
    bool prev_accel_valid;

    vector3_t accel_offset;
    vector3_t gyro_offset;
    vector3_t mag_offset;
    vector3_t mag_scale;

    imu_data_t last_data;

    TaskHandle_t task_handle;
    SemaphoreHandle_t mutex;
    bool is_running;
} imu_service_t;

esp_err_t imu_service_init(imu_service_t *service, const imu_service_config_t *config);
esp_err_t imu_service_deinit(imu_service_t *service);
esp_err_t imu_service_get_data(imu_service_t *service, imu_data_t *out_data);
esp_err_t imu_service_save_calibration(imu_service_t *service);
esp_err_t imu_service_load_calibration(imu_service_t *service);
vector3_t imu_window_get_average(imu_window_t *window, int count);
float imu_window_get_variance(imu_window_t *window, imu_axis_t axis, int count);
float imu_window_get_orientation_variance(imu_window_t *window, int count);
float imu_window_get_mean_mag(imu_window_t *window, int count);
