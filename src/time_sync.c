#include <sys/time.h>
#include <time.h>
#include "time_sync.h"
#include "app_shared.h"
#include "esp_netif_sntp.h"
#include "esp_log.h"

static const char *TAG = "time";

/* Called once the time is received */
static void on_sync(struct timeval *tv)
{
    time_t now = tv->tv_sec;
    struct tm t;
    localtime_r(&now, &t);
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &t);
    ESP_LOGI(TAG, "SNTP synchronised: %s (Philippine time)", buf);
    xEventGroupSetBits(g_net_events, EVT_TIME_SYNCED);
}

void time_sync_start(void)
{
    setenv("TZ", "PHT-8", 1);   /* UTC+8 for the logs; the database uses UTC */
    tzset();
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    cfg.sync_cb = on_sync;
    esp_netif_sntp_init(&cfg);
}

int64_t time_now_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}