#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "buzzer_service.h"

static const char *TAG = "BUZZER_SVC";

static gpio_num_t buzzer_pin = GPIO_NUM_NC;
static QueueHandle_t melody_queue = NULL;
static TaskHandle_t buzzer_task_handle = NULL;
static bool is_initialized = false;

// Predefined melodies definitions
typedef struct {
    uint32_t freq;
    uint32_t duration_ms;
} buzzer_note_t;

static const buzzer_note_t startup_melody[] = {
    {1046, 150},
    {1318, 150},
    {1568, 400}
};

static const buzzer_note_t gps_fix_melody[] = {
    {880, 100},
    {1046, 100},
    {1318, 100},
    {1760, 300}
};

static const buzzer_note_t shutdown_melody[] = {
    {1568, 150},
    {1318, 150},
    {1046, 400}
};

static const buzzer_note_t error_melody[] = {
    {440, 300},
    {0, 100},
    {440, 300}
};

static const buzzer_note_t click_melody[] = {
    {2000, 50}
};

static void get_melody(buzzer_melody_type_t type, const buzzer_note_t **notes, size_t *len) {
    switch (type) {
        case BUZZER_MELODY_STARTUP:
            *notes = startup_melody;
            *len = sizeof(startup_melody) / sizeof(buzzer_note_t);
            break;
        case BUZZER_MELODY_GPS_FIX:
            *notes = gps_fix_melody;
            *len = sizeof(gps_fix_melody) / sizeof(buzzer_note_t);
            break;
        case BUZZER_MELODY_SHUTDOWN:
            *notes = shutdown_melody;
            *len = sizeof(shutdown_melody) / sizeof(buzzer_note_t);
            break;
        case BUZZER_MELODY_ERROR:
            *notes = error_melody;
            *len = sizeof(error_melody) / sizeof(buzzer_note_t);
            break;
        case BUZZER_MELODY_CLICK:
            *notes = click_melody;
            *len = sizeof(click_melody) / sizeof(buzzer_note_t);
            break;
        default:
            *notes = NULL;
            *len = 0;
            break;
    }
}

static void play_notes_sync(const buzzer_note_t *notes, size_t len) {
    if (!notes || len == 0 || buzzer_pin == GPIO_NUM_NC) return;

    for (size_t i = 0; i < len; i++) {
        if (notes[i].freq > 0) {
            ledc_set_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0, notes[i].freq);
            ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 4096); // 50% duty
            ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
        } else {
            ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
            ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
        }

        vTaskDelay(pdMS_TO_TICKS(notes[i].duration_ms));

        // Inter-note silence
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

static void buzzer_task(void *pvParameters) {
    buzzer_melody_type_t melody_type;
    ESP_LOGI(TAG, "Buzzer async task started");
    while (1) {
        if (xQueueReceive(melody_queue, &melody_type, portMAX_DELAY) == pdTRUE) {
            const buzzer_note_t *notes = NULL;
            size_t len = 0;
            get_melody(melody_type, &notes, &len);
            if (notes && len > 0) {
                play_notes_sync(notes, len);
            }
        }
    }
}

esp_err_t buzzer_service_init(gpio_num_t pin) {
    if (is_initialized) {
        ESP_LOGW(TAG, "Buzzer service already initialized");
        return ESP_OK;
    }

    buzzer_pin = pin;

    // LEDC Timer Configuration
    ledc_timer_config_t ledc_timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .timer_num = LEDC_TIMER_0,
        .duty_resolution = LEDC_TIMER_13_BIT,
        .freq_hz = 1000,
        .clk_cfg = LEDC_AUTO_CLK
    };
    esp_err_t err = ledc_timer_config(&ledc_timer);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to config LEDC timer: %s", esp_err_to_name(err));
        return err;
    }

    // LEDC Channel Configuration
    ledc_channel_config_t ledc_channel = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .intr_type = LEDC_INTR_DISABLE,
        .gpio_num = buzzer_pin,
        .duty = 0,
        .hpoint = 0
    };
    err = ledc_channel_config(&ledc_channel);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to config LEDC channel: %s", esp_err_to_name(err));
        return err;
    }

    // Create queue for async playback
    melody_queue = xQueueCreate(5, sizeof(buzzer_melody_type_t));
    if (!melody_queue) {
        ESP_LOGE(TAG, "Failed to create melody queue");
        return ESP_ERR_NO_MEM;
    }

    // Start background task
    // NOTE: Stack must be >= 4096 words. ledc_set_freq() in ESP-IDF v5 uses
    // internal mutex + semaphore chains that consume significant stack depth.
    BaseType_t xReturned = xTaskCreate(buzzer_task, "buzzer_svc_task", 4096, NULL, 3, &buzzer_task_handle);
    if (xReturned != pdPASS) {
        ESP_LOGE(TAG, "Failed to create buzzer task");
        vQueueDelete(melody_queue);
        melody_queue = NULL;
        return ESP_ERR_NO_MEM;
    }

    is_initialized = true;
    ESP_LOGI(TAG, "Buzzer service initialized on pin %d", pin);
    return ESP_OK;
}

esp_err_t buzzer_service_play(buzzer_melody_type_t melody) {
    if (!is_initialized) {
        ESP_LOGE(TAG, "Buzzer service not initialized");
        return ESP_ERR_INVALID_STATE;
    }

    const buzzer_note_t *notes = NULL;
    size_t len = 0;
    get_melody(melody, &notes, &len);
    if (notes && len > 0) {
        play_notes_sync(notes, len);
        return ESP_OK;
    }
    return ESP_ERR_INVALID_ARG;
}

esp_err_t buzzer_service_play_async(buzzer_melody_type_t melody) {
    if (!is_initialized) {
        ESP_LOGE(TAG, "Buzzer service not initialized");
        return ESP_ERR_INVALID_STATE;
    }

    if (xQueueSend(melody_queue, &melody, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Melody queue full, dropping playback request");
        return ESP_ERR_INVALID_STATE;
    }
    return ESP_OK;
}
