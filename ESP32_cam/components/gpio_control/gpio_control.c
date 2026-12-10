#include "gpio_control.h"

#include <stddef.h>
#include "driver/gpio.h"
#include "esp_log.h"

static const char *TAG = "gpio_control";
static const int kPins[] = { GPIO_CONTROL_PIN_1, GPIO_CONTROL_PIN_2 };
static bool s_locked = true;   /* fail-safe : verrou actif au démarrage */

#define kPinCount (sizeof(kPins) / sizeof(kPins[0]))


void gpio_control_lock_set(bool locked)
{
    s_locked = locked;
}

bool gpio_control_lock_get(void)
{
    return s_locked;
}

bool gpio_control_is_supported(int pin)
{
    for (size_t i = 0; i < kPinCount; i++) {
        if (kPins[i] == pin) return true;
    }
    return false;
}

esp_err_t gpio_control_init(void)
{
    for (size_t i = 0; i < kPinCount; i++) {
        gpio_config_t io = {
            .pin_bit_mask = 1ULL << kPins[i],
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        esp_err_t err = gpio_config(&io);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "gpio_config(%d) : %s", kPins[i], esp_err_to_name(err));
            return err;
        }
        gpio_set_level(kPins[i], 0);
    }
    ESP_LOGI(TAG, "Sorties GPIO pretes : %d, %d", GPIO_CONTROL_PIN_1, GPIO_CONTROL_PIN_2);
    return ESP_OK;
}

esp_err_t gpio_control_set(int pin, bool on)
{
    if (!gpio_control_is_supported(pin)) return ESP_ERR_INVALID_ARG;
    return gpio_set_level(pin, on ? 1 : 0);
}

bool gpio_control_get(int pin)
{
    if (!gpio_control_is_supported(pin)) return false;
    return gpio_get_level(pin) == 1;
}