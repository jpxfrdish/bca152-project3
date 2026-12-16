/*
 * sensor_task.c - reads the sensors every 1 s (vTaskDelayUntil, no drift)
 * and puts each reading into g_reading_queue. It NEVER touches the
 * network, so a slow upload can't delay sensing.
 */
#include "app_shared.h"
#include "node_config.h"
#include "tasks.h"
#include "dht11.h"
#include "sensors.h"
#include "wifi_mgr.h"
#include "time_sync.h"
#include "esp_log.h"

static const char *TAG = "sensor";

void sensor_task(void *arg)
{
    TickType_t last_wake = xTaskGetTickCount();
    TickType_t last_dht  = 0;
    uint32_t   seq = 0;
    bool       warned_time = false;

    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(SENSOR_PERIOD_MS));

        sensor_reading_t r = { .seq = ++seq };
        APP_STAT_INC(samples);

        /* DHT11: read at most once every 2 s. Only a fresh,
         * checksum-valid reading is marked valid. */
        if (last_dht == 0 || (xTaskGetTickCount() - last_dht) >= pdMS_TO_TICKS(DHT_MIN_INTERVAL_MS)) {
            last_dht = xTaskGetTickCount();
            esp_err_t e = dht11_read(&r.temperature_c, &r.humidity_pct);
            if (e == ESP_OK) {
                r.th_valid = true;
            } else {
                APP_STAT_INC(dht_errors);
                ESP_LOGW(TAG, "DHT11 read REJECTED: %s", esp_err_to_name(e));
            }
        }

        r.motion = pir_read_and_clear();
        if (ldr_read(&r.light_raw, &r.light_pct) != ESP_OK) {
            r.light_raw = -1;
        }
        r.is_dark  = r.light_pct < LDR_DARK_THRESHOLD_PCT;
        r.rssi_dbm = wifi_mgr_rssi();

        if (r.th_valid) {
            ESP_LOGI(TAG, "#%lu T=%.1fC RH=%.1f%% motion=%u light=%.0f%%(raw %d)%s",
                     (unsigned long)r.seq, r.temperature_c, r.humidity_pct,
                     r.motion, r.light_pct, r.light_raw, r.is_dark ? " DARK" : "");
        } else {
            ESP_LOGI(TAG, "#%lu motion=%u light=%.0f%%(raw %d)%s",
                     (unsigned long)r.seq, r.motion, r.light_pct, r.light_raw,
                     r.is_dark ? " DARK" : "");
        }

        /* Each record needs a real timestamp, so nothing is queued
         * until the time is synced. */
        if (!(xEventGroupGetBits(g_net_events) & EVT_TIME_SYNCED)) {
            if (!warned_time) { ESP_LOGW(TAG, "time not synced yet - not queuing"); warned_time = true; }
            continue;
        }
        r.ts_ms = time_now_ms();

        /* Queue full (network down > 2 min): drop the OLDEST reading. */
        if (xQueueSend(g_reading_queue, &r, 0) != pdTRUE) {
            sensor_reading_t old;
            xQueueReceive(g_reading_queue, &old, 0);
            xQueueSend(g_reading_queue, &r, 0);
            APP_STAT_INC(queue_dropped);
        }
    }
}