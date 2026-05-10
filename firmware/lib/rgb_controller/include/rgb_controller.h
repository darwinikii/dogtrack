#pragma once

#include "esp_err.h"
#include "stdint.h"

typedef struct rgb_controller_t* rgb_controller_handle_t;

/**
 * @brief Initialize the RGB controller
 * 
 * @param gpio_num GPIO pin number for the LED
 * @param out_handle Pointer to store the handle
 * @return esp_err_t ESP_OK on success
 */
esp_err_t rgb_controller_init(int gpio_num, rgb_controller_handle_t *out_handle);

/**
 * @brief Set the color of the LED using hex value
 * 
 * @param handle Handle to the RGB controller
 * @param hex_color Color in 0xRRGGBB format
 * @return esp_err_t ESP_OK on success
 */
esp_err_t rgb_controller_set_color_hex(rgb_controller_handle_t handle, uint32_t hex_color);

/**
 * @brief Set the color of the LED using RGB values
 * 
 * @param handle Handle to the RGB controller
 * @param r Red value (0-255)
 * @param g Green value (0-255)
 * @param b Blue value (0-255)
 * @return esp_err_t ESP_OK on success
 */
esp_err_t rgb_controller_set_color_rgb(rgb_controller_handle_t handle, uint8_t r, uint8_t g, uint8_t b);

/**
 * @brief Set the brightness level
 * 
 * @param handle Handle to the RGB controller
 * @param brightness Brightness level (0-255)
 * @return esp_err_t ESP_OK on success
 */
esp_err_t rgb_controller_set_brightness(rgb_controller_handle_t handle, uint8_t brightness);

/**
 * @brief Deinitialize the RGB controller
 * 
 * @param handle Handle to the RGB controller
 * @return esp_err_t ESP_OK on success
 */
esp_err_t rgb_controller_deinit(rgb_controller_handle_t handle);
