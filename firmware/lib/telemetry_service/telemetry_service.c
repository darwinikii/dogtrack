#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "telemetry_service.h"

static const char *TAG = "TELEMETRY_SVC";

/**
 * @brief The main telemetry task that manages execution timing
 */
static void telemetry_task(void *pvParameters)
{
    telemetry_service_t *service = (telemetry_service_t *)pvParameters;
    TickType_t current_tick;

    ESP_LOGI(TAG, "Telemetry Task Started with %d jobs", service->job_count);

    while (service->is_running)
    {
        current_tick = xTaskGetTickCount();

        for (size_t i = 0; i < service->job_count; i++)
        {
            telemetry_job_t *job = &service->jobs[i];

            if (!job->enabled || job->func == NULL) continue;

            // Check if it's time to run this job
            if ((current_tick - job->last_run) >= pdMS_TO_TICKS(job->interval_ms))
            {
                // Run the job
                job->func(&service->ctx);
                
                // Update last run time
                job->last_run = current_tick;
            }
        }

        // Wait a bit before checking again
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    vTaskDelete(NULL);
}

esp_err_t telemetry_service_init(telemetry_service_t *service, telemetry_ctx_t *ctx, telemetry_job_t *jobs, size_t job_count)
{
    if (!service || !ctx || !jobs) return ESP_ERR_INVALID_ARG;

    memset(service, 0, sizeof(telemetry_service_t));
    memcpy(&service->ctx, ctx, sizeof(telemetry_ctx_t));
    
    service->jobs = jobs;
    service->job_count = job_count;
    service->is_running = true;

    // Reset last run timers
    TickType_t now = xTaskGetTickCount();
    for (size_t i = 0; i < job_count; i++) {
        service->jobs[i].last_run = now;
    }

    xTaskCreate(telemetry_task, "telemetry_svc", 4096, service, 4, &service->task_handle);

    return ESP_OK;
}

esp_err_t telemetry_service_stop(telemetry_service_t *service)
{
    if (!service) return ESP_ERR_INVALID_ARG;
    service->is_running = false;
    return ESP_OK;
}
