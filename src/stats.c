#include <string.h>
#include "app_shared.h"

static SemaphoreHandle_t s_lock;
static app_stats_t       s_stats;

void stats_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    memset(&s_stats, 0, sizeof(s_stats));
}

void stats_inc_offset(size_t offset, uint32_t n)
{
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
        uint32_t *field = (uint32_t *)((uint8_t *)&s_stats + offset);
        *field += n;
        xSemaphoreGive(s_lock);
    }
}

app_stats_t stats_get(void)
{
    app_stats_t copy = {0};
    if (xSemaphoreTake(s_lock, pdMS_TO_TICKS(50)) == pdTRUE) {
        copy = s_stats;
        xSemaphoreGive(s_lock);
    }
    return copy;
}