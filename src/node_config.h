#pragma once

/* Room name - chosen by the env in platformio.ini */
#if defined(NODE_ROOM_KITCHEN)
  #define NODE_ROOM       "kitchen"
  #define NODE_ID         "esp32-kitchen-01"
  #define NODE_HAS_SERVO  0
#elif defined(NODE_ROOM_BATHROOM)
  #define NODE_ROOM       "bathroom"
  #define NODE_ID         "esp32-bathroom-01"
  #define NODE_HAS_SERVO  0
#elif defined(NODE_ROOM_BEDROOM)
  #define NODE_ROOM       "bedroom"
  #define NODE_ID         "esp32-bedroom-01"
  #define NODE_HAS_SERVO  0
#elif defined(NODE_ROOM_LIVINGROOM)
  #define NODE_ROOM       "livingroom"
  #define NODE_ID         "esp32-livingroom-01"
  #define NODE_HAS_SERVO  1
#else
  #error "No room selected"
#endif

/* Pins (regular ESP32) */
#define PIN_DHT22        25
#define PIN_PIR          26
#define PIN_LDR_AO       34
#define PIN_SERVO        18

/* LDR: 0 = brighter gives a higher number (your 2-pin LDR + 10k) */
#define LDR_AO_INVERTED         0
#define LDR_DARK_THRESHOLD_PCT  30.0f

/* Temperature/humidity sensor: 11 = DHT11 (blue), 22 = DHT22 (white) */
#define DHT_TYPE  11

/* Timing */
#define SENSOR_PERIOD_MS        1000
#define DHT_MIN_INTERVAL_MS     2000
#define UPLOAD_PERIOD_MS        10000
#define UPLOAD_MAX_LINES        30
#define MONITOR_PERIOD_MS       30000
#define READING_QUEUE_LEN       120

/* Door / servo */
#define SERVO_LOCKED_DEG        0
#define SERVO_UNLOCKED_DEG      90
#define DOOR_RELOCK_DELAY_MS    5000
#define SERVO_MIN_PULSE_US      500
#define SERVO_MAX_PULSE_US      2500

/* FreeRTOS tasks */
#define TASK_SENSOR_PRIO     5
#define TASK_SENSOR_STACK    4096
#define TASK_SENSOR_CORE     1
#define TASK_UPLOAD_PRIO     4
#define TASK_UPLOAD_STACK    8192
#define TASK_DOOR_PRIO       6
#define TASK_DOOR_STACK      4096
#define TASK_MONITOR_PRIO    2
#define TASK_MONITOR_STACK   3072