#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "node_config.h"
#include "app_shared.h"
#include "dht11.h"
#include "sensors.h"
#include "wifi_mgr.h"
#include "time_sync.h"

static const char *TAG = "step2";

EventGroupHandle_t g_net_events;
QueueHandle_t      g_reading_queue;   /* used from Step 4 */

static void sensor_test_task(void *arg)
{
    TickType_t last_wake = xTaskGetTickCount();
    int count = 0;

    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(SENSOR_PERIOD_MS));
        count++;

        uint8_t motion = pir_read_and_clear();
        int raw = 0;
        float light = 0;
        ldr_read(&raw, &light);

        /* Show the real time once it is synced */
        char when[24] = "time not synced";
        if (xEventGroupGetBits(g_net_events) & EVT_TIME_SYNCED) {
            time_t now = time(NULL);
            struct tm t;
            localtime_r(&now, &t);
            strftime(when, sizeof(when), "%H:%M:%S", &t);
        }

        if (count % 2 == 0) {
            float t, h;
            esp_err_t e = dht11_read(&t, &h);
            if (e == ESP_OK) {
                ESP_LOGI(TAG, "[%s] T=%.1fC RH=%.1f%% motion=%u light=%.0f%% RSSI=%d",
                         when, t, h, motion, light, wifi_mgr_rssi());
            } else {
                ESP_LOGW(TAG, "[%s] DHT11 REJECTED: %s | motion=%u light=%.0f%%",
                         when, esp_err_to_name(e), motion, light);
            }
        } else {
            ESP_LOGI(TAG, "[%s] motion=%u light=%.0f%%", when, motion, light);
        }
    }
}

void app_main(void)
{
    /* NVS flash storage - Wi-Fi needs it */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    g_net_events = xEventGroupCreate();
    stats_init();

    ESP_LOGI(TAG, "Room: %s  Device ID: %s", NODE_ROOM, NODE_ID);
    ESP_ERROR_CHECK(sensors_init());

    wifi_mgr_start();      /* connects in the background */
    time_sync_start();     /* gets the time once Wi-Fi is up */

    xTaskCreatePinnedToCore(sensor_test_task, "sensor", TASK_SENSOR_STACK, NULL,
                            TASK_SENSOR_PRIO, NULL, TASK_SENSOR_CORE);
}