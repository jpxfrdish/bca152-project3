#pragma once
#include "esp_err.h"
esp_err_t servo_init(int gpio);
esp_err_t servo_set_angle(int degrees);   /* 0..180 */
