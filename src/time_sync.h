#pragma once
#include <stdint.h>

void    time_sync_start(void);   /* gets the real time from the internet */
int64_t time_now_ms(void);       /* current time in milliseconds (UTC) */