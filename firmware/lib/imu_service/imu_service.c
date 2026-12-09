#include "imu_service.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <string.h>
#include <math.h>

static const char *TAG = "IMU_SVC";

// --- MPU6050 Registers ---
#define MPU6050_REG_SMPLRT_DIV   0x19
#define MPU6050_REG_CONFIG       0x1A
#define MPU6050_REG_GYRO_CONFIG  0x1B
#define MPU6050_REG_ACCEL_CONFIG 0x1C
#define MPU6050_REG_ACCEL_XOUT_H 0x3B
#define MPU6050_REG_PWR_MGMT_1   0x6B

// --- HMC5883L Registers & Addresses ---
#define HMC5883L_I2C_ADDR        0x1E
#define HMC5883L_REG_CONFIG_A    0x00
#define HMC5883L_REG_CONFIG_B    0x01
#define HMC5883L_REG_MODE        0x02
#define HMC5883L_REG_DATAX       0x03

// --- QMC5883 Registers & Addresses ---
#define QMC5883_I2C_ADDR         0x0D
#define QMC5883_REG_DATAX        0x00
#define QMC5883_REG_CONTROL_1    0x09
#define QMC5883_REG_CONTROL_2    0x0A
#define QMC5883_REG_PERIOD       0x0B

// --- BMP180 Registers & Addresses ---
#define BMP180_I2C_ADDR          0x77
#define BMP180_REG_CALIB_START   0xAA
#define BMP180_REG_CONTROL       0xF4
#define BMP180_REG_DATA          0xF6

#define BMP180_CMD_TEMP          0x2E
#define BMP180_CMD_PRESSURE_OSR1 0x74 // Standard mode (oss = 1)

// --- Internal Helper Functions ---

static esp_err_t write_reg(i2c_port_t port, uint8_t addr, uint8_t reg, uint8_t data)
{
    uint8_t write_buf[2] = {reg, data};
    return i2c_master_write_to_device(port, addr, write_buf, sizeof(write_buf), pdMS_TO_TICKS(50));
}

static esp_err_t read_regs(i2c_port_t port, uint8_t addr, uint8_t reg, uint8_t *data, size_t len)
{
    return i2c_master_write_read_device(port, addr, &reg, 1, data, len, pdMS_TO_TICKS(50));
}

static esp_err_t calibrate_sensors(imu_service_t *service)
{
    ESP_LOGI(TAG, "Calibration: DO NOT MOVE (Leveling...)");
    vTaskDelay(pdMS_TO_TICKS(200));

    float g_sum[3] = {0}, a_sum[3] = {0};
    uint8_t data[14];
    int samples = 500;

    for (int i = 0; i < samples; i++)
    {
        // Read Accel, Temp, Gyro in one single burst read from MPU6050
        if (read_regs(service->config.i2c_port, service->config.addresses.accelerometer, MPU6050_REG_ACCEL_XOUT_H, data, 14) == ESP_OK)
        {
            a_sum[0] += (int16_t)((data[0] << 8) | data[1]);
            a_sum[1] += (int16_t)((data[2] << 8) | data[3]);
            a_sum[2] += (int16_t)((data[4] << 8) | data[5]);

            g_sum[0] += (int16_t)((data[8] << 8) | data[9]);
            g_sum[1] += (int16_t)((data[10] << 8) | data[11]);
            g_sum[2] += (int16_t)((data[12] << 8) | data[13]);
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }

    service->gyro_offset.x = g_sum[0] / samples;
    service->gyro_offset.y = g_sum[1] / samples;
    service->gyro_offset.z = g_sum[2] / samples;

    service->accel_offset.x = a_sum[0] / samples;
    service->accel_offset.y = a_sum[1] / samples;
    // With AFS_SEL = 1 (range +/-4g), sensitivity is 8192 LSB/g.
    // Gravitational vector on Z axis at rest is 1g (8192 LSB).
    service->accel_offset.z = (a_sum[2] / samples) - 8192.0f;

    ESP_LOGI(TAG, "Static Leveling Complete. G_off[%.1f, %.1f, %.1f] A_off[%.1f, %.1f, %.1f]",
             service->gyro_offset.x, service->gyro_offset.y, service->gyro_offset.z,
             service->accel_offset.x, service->accel_offset.y, service->accel_offset.z);
    return ESP_OK;
}

static void imu_window_init(imu_window_t *window, uint8_t size)
{
    window->window_size = size;
    window->current_index = 0;
    window->count = 0;
    window->buffer = calloc(size, sizeof(vector3_t));
}

static void imu_window_add(imu_window_t *window, vector3_t sample)
{
    if (!window->buffer)
        return;
    window->buffer[window->current_index] = sample;
    window->current_index = (window->current_index + 1) % window->window_size;
    if (window->count < window->window_size)
        window->count++;
}

static vector3_t imu_window_get_sample(imu_window_t *window, int index)
{
    if (index < 0 || index >= window->count)
        return (vector3_t){0, 0, 0};
    int real_index = (window->current_index - 1 - index + window->window_size) % window->window_size;
    return window->buffer[real_index];
}

static esp_err_t init_i2c_bus(const imu_service_config_t *cfg)
{
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = cfg->sda_pin,
        .scl_io_num = cfg->scl_pin,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = cfg->i2c_speed_hz,
    };
    i2c_param_config(cfg->i2c_port, &conf);
    return i2c_driver_install(cfg->i2c_port, conf.mode, 0, 0, 0);
}

static esp_err_t load_bmp180_calibration(imu_service_t *service)
{
    uint8_t data[22];
    esp_err_t err = read_regs(service->config.i2c_port, BMP180_I2C_ADDR, BMP180_REG_CALIB_START, data, 22);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to read BMP180 calibration data: %s", esp_err_to_name(err));
        return err;
    }

    service->bmp180_calib.ac1 = (int16_t)((data[0] << 8) | data[1]);
    service->bmp180_calib.ac2 = (int16_t)((data[2] << 8) | data[3]);
    service->bmp180_calib.ac3 = (int16_t)((data[4] << 8) | data[5]);
    service->bmp180_calib.ac4 = (uint16_t)((data[6] << 8) | data[7]);
    service->bmp180_calib.ac5 = (uint16_t)((data[8] << 8) | data[9]);
    service->bmp180_calib.ac6 = (uint16_t)((data[10] << 8) | data[11]);
    service->bmp180_calib.b1  = (int16_t)((data[12] << 8) | data[13]);
    service->bmp180_calib.b2  = (int16_t)((data[14] << 8) | data[15]);
    service->bmp180_calib.mb  = (int16_t)((data[16] << 8) | data[17]);
    service->bmp180_calib.mc  = (int16_t)((data[18] << 8) | data[19]);
    service->bmp180_calib.md  = (int16_t)((data[20] << 8) | data[21]);

    // Validation
    if (service->bmp180_calib.ac1 == 0 || service->bmp180_calib.ac1 == -1) {
        ESP_LOGE(TAG, "Invalid BMP180 calibration coefficients loaded.");
        return ESP_ERR_INVALID_RESPONSE;
    }

    ESP_LOGI(TAG, "BMP180 Calibration Loaded: AC1=%d, AC5=%u, MC=%d, MD=%d",
             service->bmp180_calib.ac1, service->bmp180_calib.ac5,
             service->bmp180_calib.mc, service->bmp180_calib.md);
    return ESP_OK;
}

// --- Background Task ---

static void imu_task(void *pvParameters)
{
    imu_service_t *service = (imu_service_t *)pvParameters;
    uint8_t data[14];
    uint32_t mag_counter = 0;

    // BMP180 Non-blocking state machine variables
    uint32_t bmp_counter = 0;
    uint8_t bmp_state = 0; // 0 = idle, 1 = wait temperature, 2 = wait pressure
    int32_t bmp_ut = 0;
    int32_t bmp_up = 0;

    TickType_t xLastWakeTime = xTaskGetTickCount();
    const TickType_t xFrequency = pdMS_TO_TICKS(1000 / service->config.task_rate_hz);

    uint64_t last_time = esp_timer_get_time();

    ESP_LOGI(TAG, "IMU Task started at %lu Hz (10DOF mode)", (unsigned long)service->config.task_rate_hz);

    while (service->is_running)
    {
        vTaskDelayUntil(&xLastWakeTime, xFrequency);

        uint64_t now = esp_timer_get_time();
        float dt = (float)(now - last_time) / 1000000.0f;
        if (dt <= 0 || dt > 0.1f)
            dt = 1.0f / service->config.task_rate_hz;
        last_time = now;

        bool new_mag = false;
        vector3_t a_val = {0}, g_val = {0}, m_val = {0};

        // 1. Read MPU6050 Accelerometer & Gyroscope (14 Bytes in single block)
        if (read_regs(service->config.i2c_port, service->config.addresses.accelerometer, MPU6050_REG_ACCEL_XOUT_H, data, 14) == ESP_OK)
        {
            // Accelerometer Raw
            int16_t ax_raw = (int16_t)((data[0] << 8) | data[1]);
            int16_t ay_raw = (int16_t)((data[2] << 8) | data[3]);
            int16_t az_raw = (int16_t)((data[4] << 8) | data[5]);
            
            // Gyroscope Raw
            int16_t gx_raw = (int16_t)((data[8] << 8) | data[9]);
            int16_t gy_raw = (int16_t)((data[10] << 8) | data[11]);
            int16_t gz_raw = (int16_t)((data[12] << 8) | data[13]);

            // Accelerometer scaling (AFS_SEL=1 is +/-4g, 8192 LSB/g)
            a_val = (vector3_t){
                (ax_raw - service->accel_offset.x) / 8192.0f,
                (ay_raw - service->accel_offset.y) / 8192.0f,
                (az_raw - service->accel_offset.z) / 8192.0f
            };
            imu_window_add(&service->accel_window, a_val);

            // Jerk calculation
            if (service->prev_accel_valid)
            {
                vector3_t jerk = {
                    (a_val.x - service->prev_accel.x) / dt,
                    (a_val.y - service->prev_accel.y) / dt,
                    (a_val.z - service->prev_accel.z) / dt
                };
                imu_window_add(&service->jerk_window, jerk);
            }
            service->prev_accel = a_val;
            service->prev_accel_valid = true;

            // Gyroscope scaling (FS_SEL=1 is +/-500 deg/s, 65.5 LSB/dps)
            g_val = (vector3_t){
                (gx_raw - service->gyro_offset.x) / 65.5f,
                (gy_raw - service->gyro_offset.y) / 65.5f,
                (gz_raw - service->gyro_offset.z) / 65.5f
            };
            imu_window_add(&service->gyro_window, g_val);
        }

        // 2. Read Magnetometer (QMC5883 vs HMC5883L Auto-detected)
        if (++mag_counter >= service->config.mag_rate_divider)
        {
            uint8_t compass_addr = service->is_qmc5883 ? QMC5883_I2C_ADDR : HMC5883L_I2C_ADDR;
            uint8_t compass_reg = service->is_qmc5883 ? QMC5883_REG_DATAX : HMC5883L_REG_DATAX;

            if (read_regs(service->config.i2c_port, compass_addr, compass_reg, data, 6) == ESP_OK)
            {
                int16_t mx = 0, my = 0, mz = 0;

                if (service->is_qmc5883)
                {
                    // QMC5883 format: LSB first, sequential X, Y, Z
                    mx = (int16_t)(data[0] | (data[1] << 8));
                    my = (int16_t)(data[2] | (data[3] << 8));
                    mz = (int16_t)(data[4] | (data[5] << 8));
                }
                else
                {
                    // HMC5883L format: MSB first, sequential X, Z, Y
                    mx = (int16_t)((data[0] << 8) | data[1]);
                    mz = (int16_t)((data[2] << 8) | data[3]);
                    my = (int16_t)((data[4] << 8) | data[5]);
                }

                // Filtering invalid readouts
                if (mx > -32768 && my > -32768 && mz > -32768)
                {
                    float scale_factor = service->is_qmc5883 ? 3000.0f : 1090.0f; // Scale raw values to Gauss
                    m_val = (vector3_t){
                        (mx - service->mag_offset.x) * service->mag_scale.x / scale_factor,
                        (my - service->mag_offset.y) * service->mag_scale.y / scale_factor,
                        (mz - service->mag_offset.z) * service->mag_scale.z / scale_factor
                    };
                    imu_window_add(&service->mag_window, m_val);
                    new_mag = true;
                }
            }
            mag_counter = 0;
        }
        else
        {
            m_val = imu_window_get_sample(&service->mag_window, 0);
        }

        // 3. Read Barometer & Temperature (BMP180 Non-blocking State Machine)
        if (service->bmp180_ready)
        {
            switch (bmp_state)
            {
                case 0: // IDLE, wait for next measurement interval (every 1 second = 100 ticks)
                    if (++bmp_counter >= 100)
                    {
                        if (write_reg(service->config.i2c_port, BMP180_I2C_ADDR, BMP180_REG_CONTROL, BMP180_CMD_TEMP) == ESP_OK)
                        {
                            bmp_state = 1;
                        }
                        bmp_counter = 0;
                    }
                    break;

                case 1: // Wait for Temperature conversion (required 4.5ms, we wait 1 tick = 10ms)
                    if (read_regs(service->config.i2c_port, BMP180_I2C_ADDR, BMP180_REG_DATA, data, 2) == ESP_OK)
                    {
                        bmp_ut = (data[0] << 8) | data[1];
                        
                        // Request Pressure measurement (oss = 1 standard mode, required 7.5ms, we wait 1 tick = 10ms)
                        if (write_reg(service->config.i2c_port, BMP180_I2C_ADDR, BMP180_REG_CONTROL, BMP180_CMD_PRESSURE_OSR1) == ESP_OK)
                        {
                            bmp_state = 2;
                        }
                        else
                        {
                            bmp_state = 0; // abort on fail
                        }
                    }
                    else
                    {
                        bmp_state = 0;
                    }
                    break;

                case 2: // Wait for Pressure conversion (required 7.5ms, we wait 1 tick = 10ms)
                    if (read_regs(service->config.i2c_port, BMP180_I2C_ADDR, BMP180_REG_DATA, data, 3) == ESP_OK)
                    {
                        bmp_up = ((data[0] << 16) | (data[1] << 8) | data[2]) >> 7; // oss = 1

                        // --- True Temperature Math ---
                        int32_t x1 = ((bmp_ut - (int32_t)service->bmp180_calib.ac6) * (int32_t)service->bmp180_calib.ac5) >> 15;
                        int32_t x2 = ((int32_t)service->bmp180_calib.mc << 11) / (x1 + (int32_t)service->bmp180_calib.md);
                        int32_t b5 = x1 + x2;
                        service->last_temp = ((b5 + 8) >> 4) / 10.0f;

                        // --- True Pressure Math ---
                        int32_t b6 = b5 - 4000;
                        x1 = ((int32_t)service->bmp180_calib.b2 * ((b6 * b6) >> 12)) >> 11;
                        x2 = ((int32_t)service->bmp180_calib.ac2 * b6) >> 11;
                        int32_t x3 = x1 + x2;
                        int32_t b3 = (((((int32_t)service->bmp180_calib.ac1 * 4 + x3) << 1) + 2) / 4); // oss = 1

                        x1 = ((int32_t)service->bmp180_calib.ac3 * b6) >> 13;
                        x2 = ((int32_t)service->bmp180_calib.b1 * ((b6 * b6) >> 12)) >> 16;
                        x3 = ((x1 + x2) + 2) >> 2;
                        uint32_t b4 = ((uint32_t)service->bmp180_calib.ac4 * (uint32_t)(x3 + 32768)) >> 15;
                        uint32_t b7 = ((uint32_t)bmp_up - b3) * (50000 >> 1); // oss = 1

                        int32_t p;
                        if (b7 < 0x80000000) {
                            p = (b7 * 2) / b4;
                        } else {
                            p = (b7 / b4) * 2;
                        }

                        x1 = (p >> 8) * (p >> 8);
                        x1 = (x1 * 3038) >> 16;
                        x2 = (-7357 * p) >> 16;
                        p = p + ((x1 + x2 + 3791) >> 4);

                        service->last_pressure = (float)p;

                        // --- Absolute Altitude Math (International Barometric Formula) ---
                        // Sea level standard pressure = 101325 Pa
                        service->last_altitude = 44330.0f * (1.0f - powf(service->last_pressure / 101325.0f, 0.19029496f));
                    }
                    bmp_state = 0;
                    break;

                default:
                    bmp_state = 0;
                    break;
            }
        }

        // 4. Update Orientation Filter (Madgwick AHRS)
        madgwick_set_delta_t(&service->filter, dt);
        if (new_mag)
        {
            madgwick_update(&service->filter,
                            g_val.x, g_val.y, g_val.z,
                            a_val.x, a_val.y, a_val.z,
                            m_val.x, m_val.y, m_val.z);
        }
        else
        {
            madgwick_update_imu(&service->filter,
                                g_val.x, g_val.y, g_val.z,
                                a_val.x, a_val.y, a_val.z);
        }

        // 5. Update Shared State Structure
        if (xSemaphoreTake(service->mutex, 0) == pdTRUE)
        {
            service->last_data.roll = madgwick_get_roll(&service->filter);
            service->last_data.pitch = madgwick_get_pitch(&service->filter);
            service->last_data.yaw = madgwick_get_yaw(&service->filter);
            service->last_data.accel = a_val;
            service->last_data.gyro = g_val;
            service->last_data.mag = m_val;
            
            // 10DOF telemetry outputs
            service->last_data.temperature = service->last_temp;
            service->last_data.pressure = service->last_pressure;
            service->last_data.altitude = service->last_altitude;

            service->last_data.timestamp_ms = esp_timer_get_time() / 1000;

            imu_window_add(&service->orientation_window, (vector3_t){
                                                             service->last_data.roll,
                                                             service->last_data.pitch,
                                                             service->last_data.yaw});

            xSemaphoreGive(service->mutex);
        }

        // 6. Optional Periodic Debug Print
        if (service->config.enable_debug_print && bmp_state == 0 && bmp_counter == 0)
        {
            ESP_LOGI(TAG, "DEBUG | Roll:%6.1f Pitch:%6.1f Yaw:%6.1f | Accel:[%6.3f,%6.3f,%6.3f]g | Gyro:[%6.1f,%6.1f,%6.1f]dps | Mag:[%6.3f,%6.3f,%6.3f]G | Temp:%.1fC Pres:%.0fPa Alt:%.1fm",
                     service->last_data.roll, service->last_data.pitch, service->last_data.yaw,
                     a_val.x, a_val.y, a_val.z,
                     g_val.x, g_val.y, g_val.z,
                     m_val.x, m_val.y, m_val.z,
                     service->last_temp, service->last_pressure, service->last_altitude);
        }
    }

    service->task_handle = NULL;
    vTaskDelete(NULL);
}

esp_err_t imu_service_init(imu_service_t *service, const imu_service_config_t *config)
{
    if (!service || !config)
        return ESP_ERR_INVALID_ARG;

    memset(service, 0, sizeof(imu_service_t));
    service->config = *config;

    esp_err_t err = init_i2c_bus(config);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
    {
        ESP_LOGE(TAG, "I2C Bus init failed: %s", esp_err_to_name(err));
        return err;
    }

    imu_window_init(&service->accel_window, IMU_WINDOW_SIZE);
    imu_window_init(&service->gyro_window, IMU_WINDOW_SIZE);
    imu_window_init(&service->mag_window, IMU_WINDOW_SIZE);
    imu_window_init(&service->orientation_window, IMU_WINDOW_SIZE);
    imu_window_init(&service->jerk_window, IMU_WINDOW_SIZE);

    madgwick_init(&service->filter, (float)config->task_rate_hz, 0.04f);

    service->mutex = xSemaphoreCreateMutex();
    if (!service->mutex)
        return ESP_ERR_NO_MEM;

    service->mag_scale = (vector3_t){1.0f, 1.0f, 1.0f};

    // 1. Initialize MPU6050
    // Wake up MPU6050 and set clock source to PLL with X gyro reference
    err = write_reg(config->i2c_port, config->addresses.accelerometer, MPU6050_REG_PWR_MGMT_1, 0x01);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "MPU6050 wake failed: %s. Address = 0x%02X", esp_err_to_name(err), config->addresses.accelerometer);
        vSemaphoreDelete(service->mutex);
        return err;
    }
    // Set Sample Rate = 1kHz (SMPLRT_DIV = 7)
    write_reg(config->i2c_port, config->addresses.accelerometer, MPU6050_REG_SMPLRT_DIV, 0x07);
    // Set DLPF to ~42Hz bandwidth (DLPF_CFG = 3)
    write_reg(config->i2c_port, config->addresses.accelerometer, MPU6050_REG_CONFIG, 0x03);
    // Configure Gyro range to +/- 500 deg/s (FS_SEL = 1)
    write_reg(config->i2c_port, config->addresses.accelerometer, MPU6050_REG_GYRO_CONFIG, 0x08);
    // Configure Accel range to +/- 4g (AFS_SEL = 1)
    write_reg(config->i2c_port, config->addresses.accelerometer, MPU6050_REG_ACCEL_CONFIG, 0x08);

    ESP_LOGI(TAG, "MPU6050 Accelerometer and Gyroscope initialized.");

    // 2. Initialize Magnetometer (Probe QMC5883 vs HMC5883L)
    uint8_t probe_data = 0;
    // Probe QMC5883 at 0x0D
    if (read_regs(config->i2c_port, QMC5883_I2C_ADDR, 0x0D, &probe_data, 1) == ESP_OK)
    {
        service->is_qmc5883 = true;
        ESP_LOGI(TAG, "QMC5883 Magnetometer detected at 0x0D. Initializing...");
        write_reg(config->i2c_port, QMC5883_I2C_ADDR, QMC5883_REG_CONTROL_1, 0x0D); // Continuous, 200Hz, 8G, 512 oversampling
        write_reg(config->i2c_port, QMC5883_I2C_ADDR, QMC5883_REG_CONTROL_2, 0x00);
        write_reg(config->i2c_port, QMC5883_I2C_ADDR, QMC5883_REG_PERIOD, 0x01);
    }
    else
    {
        service->is_qmc5883 = false;
        ESP_LOGI(TAG, "QMC5883 not found. Trying HMC5883L at 0x1E...");
        err = write_reg(config->i2c_port, HMC5883L_I2C_ADDR, HMC5883L_REG_CONFIG_A, 0x70); // 8-average, 15Hz ODR
        if (err == ESP_OK)
        {
            ESP_LOGI(TAG, "HMC5883L Magnetometer initialized at 0x1E.");
            write_reg(config->i2c_port, HMC5883L_I2C_ADDR, HMC5883L_REG_CONFIG_B, 0x20); // 1.3 Ga Gain
            write_reg(config->i2c_port, HMC5883L_I2C_ADDR, HMC5883L_REG_MODE, 0x00);     // Continuous
        }
        else
        {
            ESP_LOGW(TAG, "No compatible Magnetometer found (Neither QMC5883 nor HMC5883L). Compass will yield zero.");
        }
    }

    // 3. Initialize BMP180 Barometer
    if (read_regs(config->i2c_port, BMP180_I2C_ADDR, 0xD0, &probe_data, 1) == ESP_OK && probe_data == 0x55)
    {
        ESP_LOGI(TAG, "BMP180 Barometer detected at 0x77. Loading calibration parameters...");
        if (load_bmp180_calibration(service) == ESP_OK)
        {
            service->bmp180_ready = true;
            service->last_temp = 25.0f; // initial default values
            service->last_pressure = 101325.0f;
            service->last_altitude = 0.0f;
        }
    }
    else
    {
        ESP_LOGW(TAG, "BMP180 Barometer not found at 0x77. Barometer features disabled.");
        service->bmp180_ready = false;
    }

    calibrate_sensors(service);

    service->is_running = true;
    BaseType_t res = xTaskCreate(imu_task, "imu_svc", 4096, service, 10, &service->task_handle);

    if (res != pdPASS)
    {
        ESP_LOGE(TAG, "Failed to create IMU task!");
        service->is_running = false;
        vSemaphoreDelete(service->mutex);
        return ESP_FAIL;
    }

    return ESP_OK;
}

esp_err_t imu_service_get_data(imu_service_t *service, imu_data_t *out_data)
{
    if (!service || !out_data || !service->is_running)
        return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(service->mutex, pdMS_TO_TICKS(10)) == pdTRUE)
    {
        *out_data = service->last_data;
        xSemaphoreGive(service->mutex);
        return ESP_OK;
    }
    return ESP_ERR_TIMEOUT;
}

esp_err_t imu_service_save_calibration(imu_service_t *service)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open("imu_cal", NVS_READWRITE, &handle);
    if (err != ESP_OK)
        return err;
    nvs_set_blob(handle, "accel_off", &service->accel_offset, sizeof(vector3_t));
    nvs_set_blob(handle, "gyro_off", &service->gyro_offset, sizeof(vector3_t));
    nvs_set_blob(handle, "mag_off", &service->mag_offset, sizeof(vector3_t));
    nvs_set_blob(handle, "mag_scale", &service->mag_scale, sizeof(vector3_t));
    nvs_commit(handle);
    nvs_close(handle);
    return ESP_OK;
}

esp_err_t imu_service_load_calibration(imu_service_t *service)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open("imu_cal", NVS_READONLY, &handle);
    if (err != ESP_OK)
        return err;

    size_t size;

    size = sizeof(vector3_t);
    nvs_get_blob(handle, "accel_off", &service->accel_offset, &size);

    size = sizeof(vector3_t);
    nvs_get_blob(handle, "gyro_off", &service->gyro_offset, &size);

    size = sizeof(vector3_t);
    nvs_get_blob(handle, "mag_off", &service->mag_offset, &size);

    size = sizeof(vector3_t);
    nvs_get_blob(handle, "mag_scale", &service->mag_scale, &size);

    nvs_close(handle);
    return ESP_OK;
}

vector3_t imu_window_get_average(imu_window_t *window, int count)
{
    if (!window || window->count == 0)
        return (vector3_t){0, 0, 0};
    int n = (count <= 0 || count > window->count) ? window->count : count;
    vector3_t sum = {0, 0, 0};
    for (int i = 0; i < n; i++)
    {
        vector3_t s = imu_window_get_sample(window, i);
        sum.x += s.x;
        sum.y += s.y;
        sum.z += s.z;
    }
    return (vector3_t){sum.x / n, sum.y / n, sum.z / n};
}

float imu_window_get_variance(imu_window_t *window, imu_axis_t axis, int count)
{
    if (!window || window->count == 0)
        return 0.0f;

    int n = (count <= 0 || count > window->count) ? window->count : count;
    vector3_t avg = imu_window_get_average(window, n);
    float sum_sq_diff = 0;

    for (int i = 0; i < n; i++)
    {
        vector3_t s = imu_window_get_sample(window, i);
        float sample_sq_diff = 0;

        if (axis & AXIS_X) {
            float dx = s.x - avg.x;
            sample_sq_diff += (dx * dx);
        }
        if (axis & AXIS_Y) {
            float dy = s.y - avg.y;
            sample_sq_diff += (dy * dy);
        }
        if (axis & AXIS_Z) {
            float dz = s.z - avg.z;
            sample_sq_diff += (dz * dz);
        }

        sum_sq_diff += sample_sq_diff;
    }

    return sum_sq_diff / n;
}

float imu_window_get_orientation_variance(imu_window_t *window, int count)
{
    if (!window || window->count == 0)
        return 0.0f;

    int n = (count <= 0 || count > window->count) ? window->count : count;

    vector3_t avg = imu_window_get_average(window, n);

    float var = 0;

    for (int i = 0; i < n; i++)
    {
        vector3_t s = imu_window_get_sample(window, i);

        float dr = s.x - avg.x;
        float dp = s.y - avg.y;
        float dy = s.z - avg.z;

        var += dr * dr + dp * dp + dy * dy;
    }

    return var / n;
}

float imu_window_get_mean_mag(imu_window_t *window, int count)
{
    if (!window || window->count == 0)
        return 0.0f;

    int n = (count <= 0 || count > window->count) ? window->count : count;

    float sum = 0.0f;

    for (int i = 0; i < n; i++)
    {
        vector3_t s = imu_window_get_sample(window, i);

        float mag = sqrtf(
            s.x * s.x +
            s.y * s.y +
            s.z * s.z);

        sum += mag;
    }

    return sum / n;
}

esp_err_t imu_service_deinit(imu_service_t *service)
{
    if (!service)
        return ESP_ERR_INVALID_ARG;
    service->is_running = false;
    while (service->task_handle != NULL)
    {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (service->accel_window.buffer)
        free(service->accel_window.buffer);
    if (service->gyro_window.buffer)
        free(service->gyro_window.buffer);
    if (service->mag_window.buffer)
        free(service->mag_window.buffer);
    if (service->orientation_window.buffer)
        free(service->orientation_window.buffer);
    if (service->jerk_window.buffer)
        free(service->jerk_window.buffer);
    if (service->mutex)
        vSemaphoreDelete(service->mutex);
    return ESP_OK;
}
