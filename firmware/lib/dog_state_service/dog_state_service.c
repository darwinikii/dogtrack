#include "dog_state_service.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <string.h>

static const char *TAG = "DOG_STATE";

static void dog_state_task(void *pvParameters)
{
    dog_state_service_t *service = (dog_state_service_t *)pvParameters;

    TickType_t xLastWakeTime = xTaskGetTickCount();
    const TickType_t xFrequency = pdMS_TO_TICKS(1000 / service->config.task_rate_hz);

    ESP_LOGI(TAG, "Dog State Task started at %lu Hz", (unsigned long)service->config.task_rate_hz);

    while (service->is_running)
    {
        dog_state_service_update(service);
        vTaskDelayUntil(&xLastWakeTime, xFrequency);
    }

    service->task_handle = NULL;
    vTaskDelete(NULL);
}

esp_err_t dog_state_service_init(dog_state_service_t *service, gps_service_t *gps, imu_service_t *imu, const dog_state_config_t *config)
{
    if (!service || !gps || !imu || !config)
        return ESP_ERR_INVALID_ARG;

    memset(service, 0, sizeof(dog_state_service_t));
    service->gps = gps;
    service->imu = imu;
    service->config = *config;

    service->current_state = DOG_STATE_UNKNOWN;
    service->candidate_state = DOG_STATE_UNKNOWN;
    service->last_state_change_us = esp_timer_get_time();

    service->is_initialized = true;
    ESP_LOGI(TAG, "Service Initialized with confirmation window: %lu ms", (unsigned long)config->state_min_duration_ms);
    return ESP_OK;
}

esp_err_t dog_state_service_start_task(dog_state_service_t *service)
{
    if (!service || !service->is_initialized)
        return ESP_ERR_INVALID_STATE;
    if (service->is_running)
        return ESP_OK;

    service->is_running = true;
    BaseType_t res = xTaskCreate(dog_state_task, "dog_state_svc", 4096, service, service->config.task_priority, &service->task_handle);

    if (res != pdPASS)
    {
        service->is_running = false;
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t dog_state_service_stop_task(dog_state_service_t *service)
{
    if (!service || !service->is_running)
        return ESP_OK;
    service->is_running = false;
    return ESP_OK;
}

esp_err_t dog_state_service_update(dog_state_service_t *service)
{
    if (!service || !service->is_initialized)
        return ESP_ERR_INVALID_STATE;

    int64_t now = esp_timer_get_time();

    gps_data_t gps_data;
    bool gps_valid = false;
    if (gps_service_get_data(service->gps, &gps_data) != ESP_OK)
    {
        memset(&gps_data, 0, sizeof(gps_data_t));
    }
    else if ((now - gps_data.last_update_us) < 2000000)
    {
        gps_valid = true;
    }

    float accel_var_xy = imu_window_get_variance(&service->imu->accel_window, AXIS_X | AXIS_Y, 50);
    float accel_var_z  = imu_window_get_variance(&service->imu->accel_window, AXIS_Z, 50);
    float gyro_var = imu_window_get_variance(&service->imu->gyro_window, AXIS_ALL, 50);

    float gyro_mean = imu_window_get_mean_mag(&service->imu->gyro_window, 50);
    float jerk_mean = imu_window_get_mean_mag(&service->imu->jerk_window, 50);
    float orient_var = imu_window_get_orientation_variance(&service->imu->orientation_window, 50);

    float speed = gps_valid ? gps_data.speed_kmph : 0.0f;
    if (speed < 0.5f) speed = 0.0f;

    // Determination logic
    dog_state_t primary_state = DOG_STATE_UNKNOWN;

    float movement_energy = (accel_var_xy * 1.2f) + (accel_var_z * 0.7f) + gyro_var + (0.5f * jerk_mean);

    bool cond_motion = movement_energy < service->config.motion_energy_still_threshold;
    bool cond_gyro = gyro_mean < service->config.gyro_mean_still_threshold;
    bool cond_jerk = jerk_mean < service->config.jerk_still_threshold;

    bool is_still_now = cond_motion && cond_gyro && cond_jerk;

    if (is_still_now) {
        service->last_still_detect_us = now;
    }

    bool is_still = (now - service->last_still_detect_us) < (service->config.still_tolerance_ms * 1000);

    //ESP_LOGI(TAG, "STILL CHECK | movement_energy %.4f <%f ? %s | gyro_mean %.4f <%f ? %s | jerk_mean %.4f <%f ? %s | is_still=%s", movement_energy, service->config.motion_energy_still_threshold, cond_motion ? "T" : "F", gyro_mean, service->config.gyro_mean_still_threshold, cond_gyro ? "T" : "F", jerk_mean, service->config.jerk_still_threshold, cond_jerk ? "T" : "F", is_still ? "T" : "F");

    bool cond_pointing_gyro = gyro_mean < service->config.pointing_gyro_threshold;
    bool cond_orient_var = orient_var < service->config.pointing_orientation_var_threshold;

    bool orientation_stable = cond_pointing_gyro && cond_orient_var;

    //ESP_LOGI(TAG, "ORIENTATION CHECK | gyro_mean %.4f <%f ? %s | orient_var %.4f <%f ? %s | orientation_stable=%s", gyro_mean, service->config.pointing_gyro_threshold, cond_pointing_gyro ? "T" : "F", orient_var, service->config.pointing_orientation_var_threshold, cond_orient_var ? "T" : "F", orientation_stable ? "T" : "F");

    if (is_still && orientation_stable)
    {

        if (service->still_start_us == 0)
            service->still_start_us = now;

        primary_state = DOG_STATE_STOPPED;

        int64_t still_duration_ms = (now - service->still_start_us) / 1000;

        if (still_duration_ms > service->config.pointing_confirm_ms &&
            orientation_stable &&
            jerk_mean < service->config.pointing_jerk_threshold)
        {
            primary_state = DOG_STATE_POINTING;
        }
    }
    else
    {
        service->still_start_us = 0;

        float run_motion_threshold = service->config.run_motion_threshold;
        float walk_motion_threshold = service->config.walk_motion_threshold;

        float run_speed_threshold = service->config.run_speed_threshold;
        float walk_speed_threshold = service->config.walk_speed_threshold;
        
        if (service->current_state == DOG_STATE_POINTING) {
            run_motion_threshold *= 0.8f;
            walk_motion_threshold *= 0.8f;

            run_speed_threshold *= 0.7f;
            walk_speed_threshold *= 0.7f;
        }

        bool imu_running = movement_energy > run_motion_threshold;
        bool imu_walking = movement_energy > walk_speed_threshold;

        bool gps_running = speed > run_speed_threshold;
        bool gps_walking = speed > walk_speed_threshold;

        if (gps_running || imu_running)
        {
            primary_state = DOG_STATE_RUNNING;
        }
        else if ((gps_walking || imu_walking) && imu_walking)
        {
            primary_state = DOG_STATE_WALKING;
        }
        else
        {
            primary_state = DOG_STATE_STOPPED;
        }
    }

    // Hysteresis & Confirmation Timer
    if (primary_state != service->candidate_state)
    {
        service->candidate_state = primary_state;
        service->candidate_state_start_us = now;
    }
    else
    {
        int64_t confirm_duration_ms = (now - service->candidate_state_start_us) / 1000;

        if (service->candidate_state != service->current_state &&
            confirm_duration_ms >= service->config.state_min_duration_ms)
        {

            dog_state_t old_state = service->current_state;
            service->current_state = service->candidate_state;
            service->last_state_change_us = now;

            ESP_LOGI(TAG,
                     "State: %s -> %s | speed %.2f | g_var %.4f | jerk %.4f | orient %.4f",
                     dog_state_service_get_state_str(old_state),
                     dog_state_service_get_state_str(service->current_state),
                     speed,
                     gyro_var,
                     jerk_mean,
                     orient_var);

            // Notify external listeners
            if (service->config.on_state_change)
            {
                service->config.on_state_change(service->current_state, service->config.user_data);
            }
        }
    }

    return ESP_OK;
}

dog_state_t dog_state_service_get_state(dog_state_service_t *service)
{
    return service ? service->current_state : DOG_STATE_UNKNOWN;
}

uint32_t dog_state_service_get_duration_ms(dog_state_service_t *service)
{
    if (!service)
        return 0;
    return (uint32_t)((esp_timer_get_time() - service->last_state_change_us) / 1000);
}

const char *dog_state_service_get_state_str(dog_state_t state)
{
    switch (state)
    {
    case DOG_STATE_STOPPED:
        return "STOPPED";
    case DOG_STATE_WALKING:
        return "WALKING";
    case DOG_STATE_RUNNING:
        return "RUNNING";
    case DOG_STATE_POINTING:
        return "POINTING";
    default:
        return "UNKNOWN";
    }
}
