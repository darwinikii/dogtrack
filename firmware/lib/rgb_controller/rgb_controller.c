#include "rgb_controller.h"
#include "driver/rmt_tx.h"
#include "esp_log.h"
#include "esp_check.h"
#include <stdlib.h>
#include <string.h>

static const char *TAG = "RGB_CTRL";

#define WS2812_T0H_TICKS 4  // 400ns
#define WS2812_T0L_TICKS 9  // 900ns
#define WS2812_T1H_TICKS 8  // 800ns
#define WS2812_T1L_TICKS 5  // 500ns

struct rgb_controller_t {
    rmt_channel_handle_t rmt_chan;
    rmt_encoder_handle_t copy_encoder;
    uint8_t brightness;
};

esp_err_t rgb_controller_init(int gpio_num, rgb_controller_handle_t *out_handle) {
    ESP_RETURN_ON_FALSE(out_handle, ESP_ERR_INVALID_ARG, TAG, "Handle pointer is null");

    struct rgb_controller_t *dev = calloc(1, sizeof(struct rgb_controller_t));
    ESP_RETURN_ON_FALSE(dev, ESP_ERR_NO_MEM, TAG, "Failed to allocate memory");

    dev->brightness = 255;

    rmt_tx_channel_config_t tx_chan_config = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .gpio_num = gpio_num,
        .mem_block_symbols = 64,
        .resolution_hz = 10 * 1000 * 1000,
        .trans_queue_depth = 4,
    };
    
    ESP_ERROR_CHECK(rmt_new_tx_channel(&tx_chan_config, &dev->rmt_chan));

    rmt_copy_encoder_config_t copy_encoder_config = {};
    ESP_ERROR_CHECK(rmt_new_copy_encoder(&copy_encoder_config, &dev->copy_encoder));

    ESP_ERROR_CHECK(rmt_enable(dev->rmt_chan));

    *out_handle = dev;
    return ESP_OK;
}

esp_err_t rgb_controller_set_color_hex(rgb_controller_handle_t handle, uint32_t hex_color) {
    ESP_RETURN_ON_FALSE(handle, ESP_ERR_INVALID_ARG, TAG, "Invalid handle");
    uint8_t r = (hex_color >> 16) & 0xFF;
    uint8_t g = (hex_color >> 8) & 0xFF;
    uint8_t b = hex_color & 0xFF;
    return rgb_controller_set_color_rgb(handle, r, g, b);
}

esp_err_t rgb_controller_set_color_rgb(rgb_controller_handle_t handle, uint8_t r, uint8_t g, uint8_t b) {
    ESP_RETURN_ON_FALSE(handle, ESP_ERR_INVALID_ARG, TAG, "Invalid handle");

    uint32_t br = handle->brightness;
    uint8_t red = (r * br) / 255;
    uint8_t green = (g * br) / 255;
    uint8_t blue = (b * br) / 255;

    uint8_t led_data[3] = {green, red, blue};
    rmt_symbol_word_t symbols[24];

    for (int i = 0; i < 3; i++) {
        for (int j = 7; j >= 0; j--) {
            int idx = (i * 8) + (7 - j);
            if (led_data[i] & (1 << j)) {
                symbols[idx] = (rmt_symbol_word_t){{
                    .duration0 = WS2812_T1H_TICKS,
                    .level0 = 1,
                    .duration1 = WS2812_T1L_TICKS,
                    .level1 = 0
                }};
            } else {
                symbols[idx] = (rmt_symbol_word_t){{
                    .duration0 = WS2812_T0H_TICKS,
                    .level0 = 1,
                    .duration1 = WS2812_T0L_TICKS,
                    .level1 = 0
                }};
            }
        }
    }

    rmt_transmit_config_t transmit_config = {
        .loop_count = 0,
    };

    return rmt_transmit(handle->rmt_chan, handle->copy_encoder, symbols, sizeof(symbols), &transmit_config);
}

esp_err_t rgb_controller_set_brightness(rgb_controller_handle_t handle, uint8_t brightness) {
    ESP_RETURN_ON_FALSE(handle, ESP_ERR_INVALID_ARG, TAG, "Invalid handle");
    handle->brightness = brightness;
    return ESP_OK;
}

esp_err_t rgb_controller_deinit(rgb_controller_handle_t handle) {
    ESP_RETURN_ON_FALSE(handle, ESP_ERR_INVALID_ARG, TAG, "Invalid handle");
    ESP_ERROR_CHECK(rmt_disable(handle->rmt_chan));
    ESP_ERROR_CHECK(rmt_del_encoder(handle->copy_encoder));
    ESP_ERROR_CHECK(rmt_del_channel(handle->rmt_chan));
    free(handle);
    return ESP_OK;
}
