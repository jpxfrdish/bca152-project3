#pragma once
#include <stdint.h>

void   wifi_mgr_start(void);   /* connects in the background */
int8_t wifi_mgr_rssi(void);    /* Wi-Fi signal strength, 0 if not connected */