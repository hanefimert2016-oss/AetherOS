#ifndef FALCON_RTL8723BE_NATIVE_H
#define FALCON_RTL8723BE_NATIVE_H
#include "wifi_station.h"
/* User-invoked hardware bring-up; no radio activation on boot. */
int falcon_rtl_native_start(void);
int falcon_rtl_native_scan(void);
int falcon_rtl_native_admitted(void);
struct falcon_wifi_station *falcon_rtl_native_station(void);
const char *falcon_rtl_native_status(void);
const char *falcon_rtl_native_stop_detail(void);
struct falcon_rtl_rx_stats {
 falcon_u32 completed,good,dropped,crc,reports,last_desc,slot,antenna,route,ring_base,rcr;
 falcon_u32 current_desc,owned,reset,bb_mode,hisr,tx_q,tx_slot,bank;
 falcon_u32 tx_submitted,tx_completed,rx_rdu,auth_rx;
 falcon_u8 pause,fifo,cr,function,debug,grant,wlan;
};
int falcon_rtl_native_rx_stats(struct falcon_rtl_rx_stats*);
void falcon_rtl_native_stop(void);
int falcon_rtl_native_connect(falcon_size,const falcon_u8 *,falcon_size);
int falcon_rtl_native_connect_pmk(falcon_size,const falcon_u8 [32]);
#endif
