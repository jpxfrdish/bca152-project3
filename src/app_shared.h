#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

/* Event group bits: tasks wait on these */
#define EVT_WIFI_CONNECTED   BIT0
#define EVT_TIME_SYNCED      BIT1
#define EVT_MQTT_CONNECTED   BIT2

extern EventGroupHandle_t g_net_events;

/* One sensor sample (used from Step 4) */
typedef struct {
    uint32_t seq;
    int64_t  ts_ms;
    bool     th_valid;
    float    temperature_c;
    float    humidity_pct;
    uint8_t  motion;
    int      light_raw;
    float    light_pct;
    uint8_t  is_dark;
    int8_t   rssi_dbm;
} sensor_reading_t;

extern QueueHandle_t g_reading_queue;

/* Counters, protected by a mutex */
typedef struct {
    uint32_t samples;
    uint32_t dht_errors;
    uint32_t queue_dropped;
    uint32_t uploads_ok;
    uint32_t uploads_failed;
    uint32_t records_sent;
    uint32_t wifi_disconnects;
    uint32_t mqtt_disconnects;
    uint32_t door_unlocks;
    uint32_t door_rejected;
} app_stats_t;

void        stats_init(void);
app_stats_t stats_get(void);

#define APP_STAT_INC(field)    stats_inc_offset(offsetof(app_stats_t, field), 1)
#define APP_STAT_ADD(field, n) stats_inc_offset(offsetof(app_stats_t, field), (n))
void stats_inc_offset(size_t offset, uint32_t n);