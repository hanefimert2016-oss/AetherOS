#ifndef FALCON_RTL8723BE_NATIVE_H
#define FALCON_RTL8723BE_NATIVE_H
#include "wifi_station.h"
/* User-invoked hardware bring-up; no radio activation on boot. */
int falcon_rtl_native_start(void);
int falcon_rtl_native_admitted(void);
struct falcon_wifi_station *falcon_rtl_native_station(void);
const char *falcon_rtl_native_status(void);
void falcon_rtl_native_stop(void);
int falcon_rtl_native_connect(falcon_size,const falcon_u8 *,falcon_size);
#endif
