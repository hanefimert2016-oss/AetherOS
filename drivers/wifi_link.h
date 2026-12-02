#ifndef FALCON_WIFI_LINK_H
#define FALCON_WIFI_LINK_H
#include "wifi_handshake.h"
/* Frame assembly only, no RF transport. */
enum falcon_wifi_link_state { FALCON_LINK_DOWN=0,FALCON_LINK_AUTH,FALCON_LINK_ASSOC,FALCON_LINK_EAPOL,FALCON_LINK_UP };
struct falcon_wifi_link { enum falcon_wifi_link_state state; struct falcon_wpa_session wpa; falcon_u8 ssid[32],ssid_len; falcon_u16 sequence,aid; };
falcon_size falcon_wifi_link_begin(struct falcon_wifi_link *,const falcon_u8 [32],const falcon_u8 [6],const falcon_u8 [6],const falcon_u8 [32],const falcon_u8*,falcon_size,const falcon_u8*,falcon_size,falcon_u8*,falcon_size);
falcon_size falcon_wifi_link_auth_request(struct falcon_wifi_link*,falcon_u8*,falcon_size);
falcon_size falcon_wifi_link_mgmt(struct falcon_wifi_link*,const falcon_u8*,falcon_size,falcon_u8*,falcon_size);
falcon_size falcon_wifi_link_eapol(struct falcon_wifi_link*,const falcon_u8*,falcon_size,falcon_u8*,falcon_size);
int falcon_wifi_link_m4_sent(struct falcon_wifi_link*);
falcon_size falcon_wifi_link_tx(struct falcon_wifi_link*,const falcon_u8*,falcon_size,falcon_u8*,falcon_size);
falcon_size falcon_wifi_link_rx(struct falcon_wifi_link*,const falcon_u8*,falcon_size,falcon_u8*,falcon_size);
void falcon_wifi_link_end(struct falcon_wifi_link*);
#endif
