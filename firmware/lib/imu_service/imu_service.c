#include "imu_service.h"
#include "esp_log.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nvs.h"
#include <string.h>
#include <math.h>

static const char *TAG = "IMU_SVC";

// --- Register Definitions ---
#define ADXL345_REG_DATAX0 0x32
#define ADXL345_REG_POWER_CTL 0x2D
#define ADXL345_REG_DATA_FOR 0x31

#define ITG3205_REG_PWR_MGM 0x3E
#define ITG3205_REG_DLPF_FS 0x16
#define ITG3205_REG_GYRO_XOUT 0x1D

#define HMC5883L_REG_CONFIG_A 0x00
#define HMC5883L_REG_CONFIG_B 0x01
#define HMC5883L_REG_MODE 0x02
#define HMC5883L_REG_DATAX 0x03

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
    uint8_t data[6];
    int samples = 500;

    for (int i = 0; i < samples; i++)
    {
        if (read_regs(service->config.i2c_port, service->config.addresses.gyroscope, ITG3205_REG_GYRO_XOUT, data, 6) == ESP_OK)
        {
            g_sum[0] += (int16_t)((data[0] << 8) | data[1]);
            g_sum[1] += (int16_t)((data[2] << 8) | data[3]);
            g_sum[2] += (int16_t)((data[4] << 8) | data[5]);
        }
        if (read_regs(service->config.i2c_port, service->config.addresses.accelerometer, ADXL345_REG_DATAX0, data, 6) == ESP_OK)
        {
            a_sum[0] += (int16_t)(data[0] | (data[1] << 8));
            a_sum[1] += (int16_t)(data[2] | (data[3] << 8));
            a_sum[2] += (int16_t)(data[4] | (data[5] << 8));
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }

    service->gyro_offset.x = g_sum[0] / samples;
    service->gyro_offset.y = g_sum[1] / samples;
    service->gyro_offset.z = g_sum[2] / samples;

    service->accel_offset.x = a_sum[0] / samples;
    service->accel_offset.y = a_sum[1] / samples;
    service->accel_offset.z = (a_sum[2] / samples) - 256.0f;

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

// --- Background Task ---

static void imu_task(void *pvParameters)
{
    imu_service_t *service = (imu_service_t *)pvParameters;
    uint8_t data[6];
    uint32_t mag_counter = 0;

    TickType_t xLastWakeTime = xTaskGetTickCount();
    const TickType_t xFrequency = pdMS_TO_TICKS(1000 / service->config.task_rate_hz);

    uint64_t last_time = esp_timer_get_time();

    ESP_LOGI(TAG, "IMU Task started at %lu Hz", (unsigned long)service->config.task_rate_hz);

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

        // Read Accel (ADXL345)
        if (read_regs(service->config.i2c_port, service->config.addresses.accelerometer, ADXL345_REG_DATAX0, data, 6) == ESP_OK)
        {
            int16_t x = (int16_t)(data[0] | (data[1] << 8));
            int16_t y = (int16_t)(data[2] | (data[3] << 8));
            int16_t z = (int16_t)(data[4] | (data[5] << 8));
            a_val = (vector3_t){
                (x - service->accel_offset.x) / 256.0f,
                (y - service->accel_offset.y) / 256.0f,
                (z - service->accel_offset.z) / 256.0f};
            imu_window_add(&service->accel_window, a_val);

            if (service->prev_accel_valid)
            {

                vector3_t jerk = {
                    (a_val.x - service->prev_accel.x) / dt,
                    (a_val.y - service->prev_accel.y) / dt,
                    (a_val.z - service->prev_accel.z) / dt};

                imu_window_add(&service->jerk_window, jerk);
            }

            service->prev_accel = a_val;
            service->prev_accel_valid = true;
        }

        // Read Gyro (ITG3205)
        if (read_regs(service->config.i2c_port, service->config.addresses.gyroscope, ITG3205_REG_GYRO_XOUT, data, 6) == ESP_OK)
        {
            int16_t x = (int16_t)((data[0] << 8) | data[1]);
            int16_t y = (int16_t)((data[2] << 8) | data[3]);
            int16_t z = (int16_t)((data[4] << 8) | data[5]);
            g_val = (vector3_t){
                (x - service->gyro_offset.x) / 14.375f,
                (y - service->gyro_offset.y) / 14.375f,
                (z - service->gyro_offset.z) / 14.375f};
            imu_window_add(&service->gyro_window, g_val);
        }

        // Read Mag (HMC5883L)
        if (++mag_counter >= service->config.mag_rate_divider)
        {
            if (read_regs(service->config.i2c_port, service->config.addresses.compass, HMC5883L_REG_DATAX, data, 6) == ESP_OK)
            {
                int16_t x = (int16_t)((data[0] << 8) | data[1]);
                int16_t z = (int16_t)((data[2] << 8) | data[3]);
                int16_t y = (int16_t)((data[4] << 8) | data[5]);

                if (x > -4096 && y > -4096 && z > -4096)
                {
                    m_val = (vector3_t){
                        (x - service->mag_offset.x) * service->mag_scale.x,
                        (y - service->mag_offset.y) * service->mag_scale.y,
                        (z - service->mag_offset.z) * service->mag_scale.z};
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

        // Update Filter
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

        // Update shared data
        if (xSemaphoreTake(service->mutex, 0) == pdTRUE)
        {
            service->last_data.roll = madgwick_get_roll(&service->filter);
            service->last_data.pitch = madgwick_get_pitch(&service->filter);
            service->last_data.yaw = madgwick_get_yaw(&service->filter);
            service->last_data.accel = a_val;
            service->last_data.gyro = g_val;
            service->last_data.mag = m_val;
            service->last_data.timestamp_ms = esp_timer_get_time() / 1000;

            imu_window_add(&service->orientation_window, (vector3_t){
                                                             service->last_data.roll,
                                                             service->last_data.pitch,
                                                             service->last_data.yaw});

            xSemaphoreGive(service->mutex);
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

    write_reg(config->i2c_port, config->addresses.accelerometer, ADXL345_REG_DATA_FOR, 0x09);
    write_reg(config->i2c_port, config->addresses.accelerometer, ADXL345_REG_POWER_CTL, 0x08);
    write_reg(config->i2c_port, config->addresses.gyroscope, ITG3205_REG_PWR_MGM, 0x01);
    write_reg(config->i2c_port, config->addresses.gyroscope, ITG3205_REG_DLPF_FS, 0x19);
    write_reg(config->i2c_port, config->addresses.compass, HMC5883L_REG_CONFIG_A, 0x70);
    write_reg(config->i2c_port, config->addresses.compass, HMC5883L_REG_CONFIG_B, 0x20);
    write_reg(config->i2c_port, config->addresses.compass, HMC5883L_REG_MODE, 0x00);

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
