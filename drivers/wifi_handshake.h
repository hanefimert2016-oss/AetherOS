#ifndef FALCON_WIFI_HANDSHAKE_H
#define FALCON_WIFI_HANDSHAKE_H
#include "wifi_ccmp.h"
#define FALCON_RSN_MAX 257
#define FALCON_EAPOL_MAX 619
/* Restricted WPA2-PSK/CCMP, no PMF or group rekey. Caller must provide a
 * cryptographically random SNonce and actual radio association. */
enum falcon_wpa_state { FALCON_WPA_EMPTY=0,FALCON_WPA_WAIT_M1,FALCON_WPA_WAIT_M3,FALCON_WPA_M4_PENDING,FALCON_WPA_READY };
struct falcon_wpa_session {
 enum falcon_wpa_state state;
 falcon_u8 ap[6],sta[6],pmk[32],anonce[32],snonce[32],ptk[48];
 falcon_u8 ap_rsn[FALCON_RSN_MAX]; falcon_size ap_rsn_len;
 falcon_u64 replay,group_rsc;
 struct falcon_ccmp_key pairwise,group;
};
int falcon_wpa_begin(struct falcon_wpa_session *,const falcon_u8 [32],const falcon_u8 [6],const falcon_u8 [6],const falcon_u8 [32],const falcon_u8 *,falcon_size);
falcon_size falcon_wpa_receive(struct falcon_wpa_session *,const falcon_u8 [6],const falcon_u8 *,falcon_size,falcon_u8 *,falcon_size);
int falcon_wpa_m4_sent(struct falcon_wpa_session *);
void falcon_wpa_end(struct falcon_wpa_session *);
falcon_size falcon_wpa_station_rsn(falcon_u8 *,falcon_size);
falcon_size falcon_wpa_protect(struct falcon_wpa_session *,const falcon_u8 *,falcon_size,falcon_u8 *,falcon_size);
falcon_size falcon_wpa_unprotect(struct falcon_wpa_session *,const falcon_u8 *,falcon_size,falcon_u8 *,falcon_size);
#endif
