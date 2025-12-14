/*
   This example code is in the Public Domain (or CC0 licensed, at your option.)

   Unless required by applicable law or agreed to in writing, this
   software is distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR
   CONDITIONS OF ANY KIND, either express or implied.
*/

#include <stdio.h>
#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "iot_button.h"
#include "light_driver.h"

#include DEVELOPMENT_BOARD
#include "app_priv.h"

#define TAG "app_driver"

static bool g_output_state = true;

static void push_btn_cb(void *arg)
{
    app_driver_set_state(!g_output_state);
}

void app_driver_init()
{
    /* Configure push button */
    button_config_t btn_cfg = {
        .type = BUTTON_TYPE_GPIO,
        .gpio_button_config = {
            .gpio_num     = LIGHT_BUTTON_GPIO,
            .active_level = LIGHT_BUTTON_ACTIVE_LEVEL,
        },
    };
    button_handle_t btn_handle = iot_button_create(&btn_cfg);
    if (btn_handle) {
        iot_button_register_cb(btn_handle, BUTTON_PRESS_UP, push_btn_cb);
    }

    /**
     * @brief Light driver initialization
     */
    light_driver_config_t driver_config = {
        .gpio_red        = LIGHT_GPIO_RED,
        .gpio_green      = LIGHT_GPIO_GREEN,
        .gpio_blue       = LIGHT_GPIO_BLUE,
        .gpio_cold       = LIGHT_GPIO_COLD,
        .gpio_warm       = LIGHT_GPIO_WARM,
        .fade_period_ms  = LIGHT_FADE_PERIOD_MS,
        .blink_period_ms = LIGHT_BLINK_PERIOD_MS,
        .freq_hz         = LIGHT_FREQ_HZ,
        .clk_cfg         = LEDC_USE_APB_CLK,
        .duty_resolution = LEDC_TIMER_11_BIT,
    };
    ESP_ERROR_CHECK(light_driver_init(&driver_config));
    light_driver_set_switch(true);
}

int IRAM_ATTR app_driver_set_state(bool state)
{
    if (g_output_state != state) {
        g_output_state = state;
        if (g_output_state) {
            // light on
            ESP_LOGI(TAG, "Light ON");
            light_driver_set_rgb(255, 0, 0);
            // light_driver_set_switch(true);
        } else {
            // light off
            ESP_LOGI(TAG, "Light OFF");
            light_driver_set_switch(false);
        }
    }
    return ESP_OK;
}

bool app_driver_get_state(void)
{
    return g_output_state;
}


static uint8_t g_dim_level = 100; // Độ sáng hiện tại (0 - 100)
int app_driver_set_brightness(uint8_t brightness)
{
   
   
    if (brightness > 100) {
        brightness = 100;
    }
    g_dim_level = brightness;

    ESP_LOGI(TAG, "Set brightness: %d", g_dim_level);

    if (g_output_state) {
        // light_driver_fade_brightness(g_dim_level);
        light_driver_set_rgb(0, 0, 0);
    } else if (g_dim_level > 0) {
        // Nếu đang OFF nhưng set brightness >0 thì bật lại
        g_output_state = true;
        // light_driver_set_switch(true);
        // light_driver_set_rgb(0, 0, 0);
        light_driver_fade_brightness(g_dim_level);
    }

    return ESP_OK;
}

uint8_t app_driver_get_brightness(void)
{
    return g_dim_level;
}
