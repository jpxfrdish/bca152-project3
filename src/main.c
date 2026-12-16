/*
 * main.c - BCA152 Project 3, ESP-IDF entry point (app_main).
 *
 * Start-up:
 *   1. NVS (needed by Wi-Fi), shared objects (event group, queue, mutex)
 *   2. print the node identity (room, device id, MAC)
 *   3. GPIO / ADC / DHT11 init
 *   4. Wi-Fi + SNTP (run in the background)
 *   5. FreeRTOS tasks: sensor, upload, monitor
 */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_log.h"

#include "node_config.h"
#include "app_shared.h"
#include "tasks.h"
#include "sensors.h"
#include "wifi_mgr.h"
#include "time_sync.h"
#include "secrets.h"

static const char *TAG = "main";

EventGroupHandle_t g_net_events;
QueueHandle_t      g_reading_queue;

static TaskHandle_t s_sensor_h, s_upload_h, s_monitor_h;

/* Health report every MONITOR_PERIOD_MS: memory, counters, free stack. */
void monitor_task(void *arg)
{
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(MONITOR_PERIOD_MS));
        app_stats_t s = stats_get();
        EventBits_t b = xEventGroupGetBits(g_net_events);
        ESP_LOGI("health",
            "[%s] up=%llus heap=%lu min=%lu | wifi=%d time=%d | q=%u | "
            "samples=%lu dht_err=%lu dropped=%lu sent=%lu ok=%lu fail=%lu wifi_drop=%lu",
            NODE_ID, (unsigned long long)(esp_timer_get_time() / 1000000),
            (unsigned long)esp_get_free_heap_size(), (unsigned long)esp_get_minimum_free_heap_size(),
            !!(b & EVT_WIFI_CONNECTED), !!(b & EVT_TIME_SYNCED),
            (unsigned)uxQueueMessagesWaiting(g_reading_queue),
            (unsigned long)s.samples, (unsigned long)s.dht_errors, (unsigned long)s.queue_dropped,
            (unsigned long)s.records_sent, (unsigned long)s.uploads_ok, (unsigned long)s.uploads_failed,
            (unsigned long)s.wifi_disconnects);
        ESP_LOGI("health", "stack free: sensor=%u upload=%u monitor=%u",
            (unsigned)uxTaskGetStackHighWaterMark(s_sensor_h),
            (unsigned)uxTaskGetStackHighWaterMark(s_upload_h),
            (unsigned)uxTaskGetStackHighWaterMark(s_monitor_h));
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    g_net_events    = xEventGroupCreate();
    g_reading_queue = xQueueCreate(READING_QUEUE_LEN, sizeof(sensor_reading_t));
    stats_init();
    configASSERT(g_net_events && g_reading_queue);

    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    ESP_LOGI(TAG, "==============================================");
    ESP_LOGI(TAG, " BCA152 Project 3 node");
    ESP_LOGI(TAG, " room      : %s", NODE_ROOM);
    ESP_LOGI(TAG, " device id : %s", NODE_ID);
    ESP_LOGI(TAG, " MAC       : %02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    ESP_LOGI(TAG, "==============================================");

    ESP_ERROR_CHECK(sensors_init());
    wifi_mgr_start();
    time_sync_start();

    xTaskCreatePinnedToCore(sensor_task, "sensor", TASK_SENSOR_STACK, NULL,
                            TASK_SENSOR_PRIO, &s_sensor_h, TASK_SENSOR_CORE);
    xTaskCreate(upload_task,  "upload",  TASK_UPLOAD_STACK,  NULL, TASK_UPLOAD_PRIO,  &s_upload_h);
    xTaskCreate(monitor_task, "monitor", TASK_MONITOR_STACK, NULL, TASK_MONITOR_PRIO, &s_monitor_h);

#if NODE_HAS_SERVO
    door_start();     /* living room only: servo + MQTT door lock */
#endif
    ESP_LOGI(TAG, "all tasks started");
}
