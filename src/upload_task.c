/*
 * upload_task.c - every UPLOAD_PERIOD_MS, takes readings out of
 * g_reading_queue and writes them to InfluxDB (v2 HTTP write API).
 *
 *  - Uses "Authorization: Token <write-only token>".
 *  - https:// URLs are checked against the ESP-IDF certificate bundle.
 *  - Network / 5xx / 429 failure: the batch is KEPT and retried later.
 *  - 4xx (bad token or data): the batch is dropped and logged.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "app_shared.h"
#include "node_config.h"
#include "tasks.h"
#include "secrets.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_log.h"

static const char *TAG = "influx";

#define LINE_MAX_LEN 320
#define BUF_LEN      (UPLOAD_MAX_LINES * LINE_MAX_LEN)

static char  *s_buf;
static size_t s_len;
static int    s_lines;
static esp_http_client_handle_t s_client;

/* One reading -> one line of InfluxDB "line protocol" */
static int format_line(char *out, size_t cap, const sensor_reading_t *r)
{
    char th[64] = "";
    if (r->th_valid) {
        snprintf(th, sizeof(th), "temperature_c=%.1f,humidity_pct=%.1f,",
                 r->temperature_c, r->humidity_pct);
    }
    char light[96] = "";
    if (r->light_raw >= 0) {
        snprintf(light, sizeof(light), "light_raw=%di,light_pct=%.1f,is_dark=%ui,",
                 r->light_raw, r->light_pct, r->is_dark);
    }
    app_stats_t s = stats_get();
    return snprintf(out, cap,
        "environment,room=" NODE_ROOM ",node_id=" NODE_ID " "
        "%s%smotion=%ui,rssi_dbm=%di,heap_free=%lui,uptime_s=%llui,dht_errors=%lui,seq=%lui "
        "%lld\n",
        th, light, r->motion, r->rssi_dbm,
        (unsigned long)esp_get_free_heap_size(),
        (unsigned long long)(esp_timer_get_time() / 1000000),
        (unsigned long)s.dht_errors, (unsigned long)r->seq,
        (long long)r->ts_ms);
}

static esp_http_client_handle_t make_client(void)
{
    static char url[256];
    snprintf(url, sizeof(url), "%s/api/v2/write?org=%s&bucket=%s&precision=ms",
             INFLUX_URL, INFLUX_ORG, INFLUX_BUCKET);
    esp_http_client_config_t cfg = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 8000,
        .keep_alive_enable = true,
    };
    if (strncmp(INFLUX_URL, "https://", 8) == 0) {
        cfg.crt_bundle_attach = esp_crt_bundle_attach;   /* verify TLS */
    }
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
        if (c == NULL) {
        ESP_LOGE(TAG, "bad INFLUX_URL \"%s\" - it must start with http:// or https://", INFLUX_URL);
        return NULL;
    }
    esp_http_client_set_header(c, "Authorization", "Token " INFLUX_TOKEN);
    esp_http_client_set_header(c, "Content-Type", "text/plain; charset=utf-8");
    return c;
}

/* returns true if the batch is finished (sent OR permanently rejected) */
static bool post_batch(void)
{
    if (!s_client) s_client = make_client();
        if (!s_client) {                       /* bad URL: keep the batch */
        APP_STAT_INC(uploads_failed);
        return false;
    }
    esp_http_client_set_post_field(s_client, s_buf, (int)s_len);
    esp_err_t err = esp_http_client_perform(s_client);
    int status = err == ESP_OK ? esp_http_client_get_status_code(s_client) : -1;

    if (err == ESP_OK && status == 204) {
        APP_STAT_INC(uploads_ok);
        APP_STAT_ADD(records_sent, s_lines);
        ESP_LOGI(TAG, "wrote %d records (HTTP 204)", s_lines);
        return true;
    }

    APP_STAT_INC(uploads_failed);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "upload failed: %s - will retry", esp_err_to_name(err));
    } else if (status == 429 || status >= 500) {
        ESP_LOGW(TAG, "server busy/error HTTP %d - will retry", status);
    } else {
        ESP_LOGE(TAG, "rejected HTTP %d (check token/org/bucket) - batch dropped", status);
        return true;
    }
    /* connection problem: make a fresh client next time */
    esp_http_client_cleanup(s_client);
    s_client = NULL;
    return false;
}

void upload_task(void *arg)
{
    s_buf = malloc(BUF_LEN);
    configASSERT(s_buf);
    TickType_t last_wake = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(UPLOAD_PERIOD_MS));

        if (!(xEventGroupGetBits(g_net_events) & EVT_WIFI_CONNECTED)) {
            ESP_LOGW(TAG, "Wi-Fi down - %u records waiting",
                     (unsigned)uxQueueMessagesWaiting(g_reading_queue));
            continue;
        }

        /* Keep sending batches until the queue is empty or a send fails. */
        for (;;) {
            if (s_lines == 0) {                       /* build a new batch */
                sensor_reading_t r;
                s_len = 0;
                while (s_lines < UPLOAD_MAX_LINES &&
                       xQueueReceive(g_reading_queue, &r, 0) == pdTRUE) {
                    int n = format_line(s_buf + s_len, BUF_LEN - s_len, &r);
                    if (n > 0 && s_len + n < BUF_LEN) { s_len += n; s_lines++; }
                }
                if (s_lines == 0) break;              /* nothing to send */
            }
            if (!post_batch()) break;                 /* keep batch, retry later */
            s_lines = 0;
            s_len = 0;
        }
    }
}