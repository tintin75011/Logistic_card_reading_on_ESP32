#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Broches contrôlables (modifiables ici si besoin). */
#define GPIO_CONTROL_PIN_1 13
#define GPIO_CONTROL_PIN_2 14

esp_err_t gpio_control_init(void);
esp_err_t gpio_control_set(int pin, bool on);
bool gpio_control_get(int pin);
bool gpio_control_is_supported(int pin);
void gpio_control_lock_set(bool locked);
bool gpio_control_lock_get(void);

#ifdef __cplusplus
}
#endif