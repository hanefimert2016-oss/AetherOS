#ifndef FALCON_WIFI_AES_H
#define FALCON_WIFI_AES_H
#include "falcon_wire_types.h"
struct falcon_aes128 { falcon_u8 rk[176]; };
void falcon_aes128_init(struct falcon_aes128 *,const falcon_u8 [16]);
void falcon_aes128_encrypt(const struct falcon_aes128 *,const falcon_u8 [16],falcon_u8 [16]);
void falcon_aes128_decrypt(const struct falcon_aes128 *,const falcon_u8 [16],falcon_u8 [16]);
int falcon_aes_unwrap(const falcon_u8 [16],const falcon_u8 *,falcon_size,falcon_u8 *,falcon_size);
int falcon_ccm_encrypt(const falcon_u8 [16],const falcon_u8 [13],const falcon_u8 *,falcon_size,const falcon_u8 *,falcon_size,falcon_u8 *,falcon_u8 [8]);
int falcon_ccm_decrypt(const falcon_u8 [16],const falcon_u8 [13],const falcon_u8 *,falcon_size,const falcon_u8 *,falcon_size,const falcon_u8 [8],falcon_u8 *);
#endif
