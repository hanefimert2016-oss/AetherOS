#ifndef FALCON_WIFI_CCMP_H
#define FALCON_WIFI_CCMP_H
#include "falcon_wire_types.h"
struct falcon_ccmp_key { falcon_u8 key[16]; falcon_u8 id, valid; falcon_u64 tx_pn, rx_pn[17]; };
int falcon_ccmp_key_init(struct falcon_ccmp_key *,const falcon_u8 [16],unsigned,falcon_u64);
falcon_size falcon_ccmp_protect(struct falcon_ccmp_key *,const falcon_u8 *,falcon_size,falcon_u8 *,falcon_size);
falcon_size falcon_ccmp_unprotect(struct falcon_ccmp_key *,const falcon_u8 *,falcon_size,falcon_u8 *,falcon_size);
#endif
