#pragma once

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lora_service.h"
#include "gps_service.h"
#include "imu_service.h"
#include "battery_service.h"

/**
 * @brief Telemetry Job Function Signature
 * @param ctx Pointer to the telemetry_ctx_t
 */
typedef void (*telemetry_job_fn_t)(void *ctx);

/**
 * @brief Structure defining a periodic telemetry job
 */
typedef struct {
    const char* name;          /*!< Name of the job for logging */
    uint32_t interval_ms;      /*!< Execution interval in milliseconds */
    telemetry_job_fn_t func;   /*!< The function to execute */
    TickType_t last_run;       /*!< Internal: Timestamp of last execution */
    bool enabled;              /*!< Whether the job is active */
} telemetry_job_t;

/**
 * @brief Context containing all service handles needed by jobs
 */
typedef struct {
    lora_service_t *lora;
    gps_service_t *gps;
    imu_service_t *imu;
    battery_service_t *battery;
} telemetry_ctx_t;

/**
 * @brief Telemetry Service Structure
 */
typedef struct {
    telemetry_ctx_t ctx;
    telemetry_job_t *jobs;
    size_t job_count;
    TaskHandle_t task_handle;
    bool is_running;
} telemetry_service_t;

/**
 * @brief Initialize and start the Telemetry Service
 */
esp_err_t telemetry_service_init(telemetry_service_t *service, telemetry_ctx_t *ctx, telemetry_job_t *jobs, size_t job_count);

/**
 * @brief Stop the Telemetry Service
 */
esp_err_t telemetry_service_stop(telemetry_service_t *service);
