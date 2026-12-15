#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t sensors_init(void);
uint8_t   pir_read_and_clear(void);
esp_err_t ldr_read(int *raw, float *light_pct);