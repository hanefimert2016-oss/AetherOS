#ifndef FALCON_WIFI_STATION_H
#define FALCON_WIFI_STATION_H
#include "wifi_scan.h"
#include "wifi_link.h"
enum falcon_station_state { FWS_IDLE,FWS_SCAN,FWS_SCAN_DONE,FWS_CONNECT,FWS_UP,FWS_ERROR };
enum falcon_station_error { FWS_E_NONE,FWS_E_RADIO,FWS_E_TIMEOUT,FWS_E_AUTH,FWS_E_RANDOM,FWS_E_SECURITY,FWS_E_TUNE,FWS_E_RX,FWS_E_TX };
/* One caller, no reentrant callbacks. Radio TX must copy the complete MPDU
 * before returning success; RX returns one FCS-stripped, CRC-checked MPDU.
 * Tune is passive: never probe or transmit during scan. All callbacks must
 * be bounded and fail on hardware error. rng must be cryptographically secure.
 * No device is registered by a synthetic implementation in production. */
struct falcon_wifi_radio {
 void *ctx;
 int (*ready)(void *);
 int (*channel)(void *,unsigned);
 int (*tx)(void *,const falcon_u8 *,falcon_size);
 int (*rx)(void *,falcon_u8 *,falcon_size,falcon_size *,falcon_i16 *);
 int (*rng)(void *,falcon_u8 *,falcon_size);
 falcon_u32 (*ms)(void *);
 falcon_u8 mac[6];falcon_u16 allowed_channels;
};
struct falcon_station_ap {
 struct falcon_wifi_ap ap;
 falcon_u8 rsn[FALCON_RSN_MAX];
 falcon_u16 rsn_len;
};
/* Longer passive dwell, with a second sweep only if no visible AP was found. */
#define FALCON_SCAN_DWELL_MS 650u
#define FALCON_SCAN_RETRY_DWELL_MS 900u
#define FALCON_AUTH_RETRY_MS 2000u
#define FALCON_AUTH_ATTEMPTS 3u
/* Survive short RX stalls without falsely reporting a lost association. */
#define FALCON_LINK_IDLE_MS 20000u
struct falcon_wifi_station {
 struct falcon_wifi_radio radio;
 struct falcon_wifi_link link;
 struct falcon_station_ap aps[FALCON_WIFI_SCAN_MAX];
 falcon_size count;
 enum falcon_station_state state;
 enum falcon_station_error error;
 enum falcon_station_state failed_from;
 enum falcon_wifi_link_state failed_link;
 unsigned failed_channel;
 falcon_u32 deadline,last_beacon;
 unsigned channel,scan_pass,scan_frames,scan_beacons,scan_rejected,scan_hidden,scan_mismatch,auth_attempts;
 falcon_u8 initialized,polling;
};
typedef void (*falcon_wifi_ethernet_rx)(void *,const falcon_u8 *,falcon_size);
int falcon_station_init(struct falcon_wifi_station *,const struct falcon_wifi_radio *);
int falcon_station_scan(struct falcon_wifi_station *);
const char *falcon_station_error_text(const struct falcon_wifi_station *);
int falcon_station_connect(struct falcon_wifi_station *,falcon_size,const falcon_u8 *,falcon_size);
int falcon_station_connect_pmk(struct falcon_wifi_station *,falcon_size,const falcon_u8 [32]);
void falcon_station_poll(struct falcon_wifi_station *,falcon_wifi_ethernet_rx,void *);
int falcon_station_send(struct falcon_wifi_station *,const falcon_u8 *,falcon_size);
void falcon_station_disconnect(struct falcon_wifi_station *);
#endif
