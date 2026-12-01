#ifndef FALCON_WPA2_PSK_H
#define FALCON_WPA2_PSK_H
#include "falcon_wire_types.h"
int falcon_wpa2_pmk(const falcon_u8 *, falcon_size, const falcon_u8 *, falcon_size, falcon_u8 [32]);
int falcon_wpa2_ptk(const falcon_u8 [32], const falcon_u8 [6], const falcon_u8 [6], const falcon_u8 [32], const falcon_u8 [32], falcon_u8 [48]);
int falcon_wpa2_mic(const falcon_u8 [16], const falcon_u8 *, falcon_size, falcon_u8 [16]);
int falcon_wpa2_mic_verify(const falcon_u8 [16], const falcon_u8 *, falcon_size);
void falcon_wifi_secret_clear(void *, falcon_size);
#endif
