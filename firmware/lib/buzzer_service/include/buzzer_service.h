#pragma once

#include "esp_err.h"
#include "driver/gpio.h"

typedef enum {
    BUZZER_MELODY_STARTUP,
    BUZZER_MELODY_GPS_FIX,
    BUZZER_MELODY_SHUTDOWN,
    BUZZER_MELODY_ERROR,
    BUZZER_MELODY_CLICK
} buzzer_melody_type_t;

/**
 * @brief Initialize the Buzzer Service
 * @param pin GPIO pin connected to the passive buzzer
 */
esp_err_t buzzer_service_init(gpio_num_t pin);

/**
 * @brief Play a predefined melody synchronously (blocks calling task)
 * @param melody The melody type to play
 */
esp_err_t buzzer_service_play(buzzer_melody_type_t melody);

/**
 * @brief Play a predefined melody asynchronously (non-blocking, queues the melody)
 * @param melody The melody type to play
 */
esp_err_t buzzer_service_play_async(buzzer_melody_type_t melody);
