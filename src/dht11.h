#pragma once
#include "esp_err.h"
#include "driver/gpio.h"

void      dht11_init(gpio_num_t pin);
esp_err_t dht11_read(float *temperature_c, float *humidity_pct);