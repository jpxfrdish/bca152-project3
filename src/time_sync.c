/* time_sync.c - gives every record a real UTC timestamp.
 *
 * Plan A: SNTP. If no answer, every 10 s try the next NTP server.
 * Plan B: some networks (school Wi-Fi, mobile hotspots) block NTP.
 *         Then read the clock from the "Date" header that the local
 *         InfluxDB server sends back from GET /ping.                    */
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>
#include "time_sync.h"
#include "app_shared.h"
#include "secrets.h"
#include "esp_netif_sntp.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"

static const char *TAG = "time";

/* the last one is time.cloudflare.com as a plain IP, in case DNS fails */
static const char *NTP_SERVERS[] = { "pool.ntp.org", "time.google.com", "162.159.200.1" };
#define NUM_NTP_SERVERS 3

static void on_sync(struct timeval *tv)
{
    time_t now = tv->tv_sec;
    struct tm t;
    localtime_r(&now, &t);
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &t);
    ESP_LOGI(TAG, "time synchronised: %s (Philippine time)", buf);
    xEventGroupSetBits(g_net_events, EVT_TIME_SYNCED);
}

static void start_sntp(const char *server)
{
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(server);
    cfg.sync_cb = on_sync;
    esp_netif_sntp_init(&cfg);
}

/* ---------- Plan B: HTTP "Date" header from the InfluxDB server ---------- */
static int64_t s_http_epoch = -1;

/* days since 1970-01-01 for a calendar date (UTC) */
static int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int64_t yoe = y - era * 400;
    int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static esp_err_t http_event(esp_http_client_event_t *e)
{
    /* e.g.  Date: Wed, 16 Dec 2026 02:19:05 GMT */
    if (e->event_id == HTTP_EVENT_ON_HEADER && strcasecmp(e->header_key, "Date") == 0) {
        char mon[4] = "";
        int d, y, hh, mm, ss;
        if (sscanf(e->header_value, "%*[^,], %d %3s %d %d:%d:%d",
                   &d, mon, &y, &hh, &mm, &ss) == 6) {
            const char *months = "JanFebMarAprMayJunJulAugSepOctNovDec";
            const char *p = strstr(months, mon);
            if (p != NULL && strlen(mon) == 3) {
                int m = (int)(p - months) / 3 + 1;
                s_http_epoch = days_from_civil(y, m, d) * 86400LL + hh * 3600 + mm * 60 + ss;
            }
        }
    }
    return ESP_OK;
}

static bool time_from_server(void)
{
    char url[192];
    snprintf(url, sizeof(url), "%s/ping", INFLUX_URL);
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 5000,
        .event_handler = http_event,
    };
    if (strncmp(INFLUX_URL, "https://", 8) == 0) {
        cfg.crt_bundle_attach = esp_crt_bundle_attach;
    }
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (c == NULL) return false;
    s_http_epoch = -1;
    esp_err_t err = esp_http_client_perform(c);
    esp_http_client_cleanup(c);
    if (err != ESP_OK || s_http_epoch < 0) {
        ESP_LOGW(TAG, "could not read the time from the server either (%s)", esp_err_to_name(err));
        return false;
    }
    struct timeval tv = { .tv_sec = (time_t)s_http_epoch };
    settimeofday(&tv, NULL);
    ESP_LOGW(TAG, "NTP seems blocked here - took the time from the InfluxDB server");
    on_sync(&tv);
    return true;
}

/* Every 10 s until the time is known: next NTP server, then Plan B. */
static void time_task(void *arg)
{
    int tries = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        EventBits_t b = xEventGroupGetBits(g_net_events);
        if (b & EVT_TIME_SYNCED) {
            vTaskDelete(NULL);              /* done; SNTP keeps re-syncing */
        }
        if (!(b & EVT_WIFI_CONNECTED)) {
            continue;
        }
        tries++;
        if (tries >= 2 && time_from_server()) {
            continue;
        }
        const char *next = NTP_SERVERS[tries % NUM_NTP_SERVERS];
        ESP_LOGW(TAG, "no time yet - trying NTP server %s", next);
        esp_netif_sntp_deinit();
        start_sntp(next);
    }
}

void time_sync_start(void)
{
    setenv("TZ", "PHT-8", 1);   /* UTC+8 for log display; records use UTC */
    tzset();
    start_sntp(NTP_SERVERS[0]);
    xTaskCreate(time_task, "time", 6144, NULL, 3, NULL);
}

int64_t time_now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}