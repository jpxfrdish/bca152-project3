/* servo.c - hobby servo on LEDC PWM: 50 Hz, 500-2500 us pulse = 0-180 deg. */
#include "servo.h"
#include "node_config.h"
#include "driver/ledc.h"

#define SERVO_TIMER     LEDC_TIMER_0
#define SERVO_CHANNEL   LEDC_CHANNEL_0
#define SERVO_MODE      LEDC_LOW_SPEED_MODE
#define SERVO_RES       LEDC_TIMER_14_BIT
#define SERVO_FREQ_HZ   50
#define SERVO_PERIOD_US 20000

esp_err_t servo_init(int gpio)
{
    ledc_timer_config_t t = {
        .speed_mode = SERVO_MODE, .timer_num = SERVO_TIMER,
        .duty_resolution = SERVO_RES, .freq_hz = SERVO_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    esp_err_t e = ledc_timer_config(&t);
    if (e != ESP_OK) return e;
    ledc_channel_config_t c = {
        .gpio_num = gpio, .speed_mode = SERVO_MODE, .channel = SERVO_CHANNEL,
        .timer_sel = SERVO_TIMER, .duty = 0, .hpoint = 0,
    };
    return ledc_channel_config(&c);
}

esp_err_t servo_set_angle(int degrees)
{
    if (degrees < 0)   degrees = 0;
    if (degrees > 180) degrees = 180;
    uint32_t pulse_us = SERVO_MIN_PULSE_US +
        (uint32_t)degrees * (SERVO_MAX_PULSE_US - SERVO_MIN_PULSE_US) / 180;
    uint32_t duty = pulse_us * ((1U << 14) - 1) / SERVO_PERIOD_US;
    esp_err_t e = ledc_set_duty(SERVO_MODE, SERVO_CHANNEL, duty);
    if (e != ESP_OK) return e;
    return ledc_update_duty(SERVO_MODE, SERVO_CHANNEL);
}
