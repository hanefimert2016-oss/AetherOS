#ifndef FALCON_WIFI_SCAN_H
#define FALCON_WIFI_SCAN_H
#include "falcon_wire_types.h"
#define FALCON_WIFI_SCAN_MAX 32
struct falcon_wifi_ap { falcon_u8 bssid[6], ssid[32], ssid_len, channel, privacy, rsn, psk, ccmp; falcon_i16 rssi_dbm; };
struct falcon_wifi_scan { struct falcon_wifi_ap entries[FALCON_WIFI_SCAN_MAX]; falcon_size count; };
int falcon_wifi_parse(const falcon_u8 *,falcon_size,falcon_i16,struct falcon_wifi_ap *);
int falcon_wifi_scan_add(struct falcon_wifi_scan *,const falcon_u8 *,falcon_size,falcon_i16);
#endif
