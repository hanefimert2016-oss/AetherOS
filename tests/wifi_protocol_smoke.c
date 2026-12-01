#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "wifi_aes.h"
#include "wpa2_psk.h"
#include "wifi_link.h"
#include "rtl8723be_pci.h"
#include "wifi_scan.h"
static falcon_u32 cfg[64];
static falcon_u32 readcfg(falcon_u32 b,falcon_u32 d,falcon_u32 f,falcon_u32 o){assert(b==0&&d==1&&f==0&&o<256&&!(o%4));return cfg[o/4];}
int main(void){
 const falcon_u8 key[16]={0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0a,0x0b,0x0c,0x0d,0x0e,0x0f};
 const falcon_u8 in[16]={0x00,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff};
 const falcon_u8 expected[16]={0x69,0xc4,0xe0,0xd8,0x6a,0x7b,0x04,0x30,0xd8,0xcd,0xb7,0x80,0x70,0xb4,0xc5,0x5a};
 struct falcon_aes128 a;falcon_u8 b[32];falcon_aes128_init(&a,key);falcon_aes128_encrypt(&a,in,b);assert(!memcmp(b,expected,16));falcon_aes128_decrypt(&a,b,b);assert(!memcmp(b,in,16));
 const falcon_u8 pmk[32]={0xf4,0x2c,0x6f,0xc5,0x2d,0xf0,0xeb,0xef,0x9e,0xbb,0x4b,0x90,0xb3,0x8a,0x5f,0x90,0x2e,0x83,0xfe,0x1b,0x13,0x5a,0x70,0xe2,0x3a,0xed,0x76,0x2e,0x97,0x10,0xa1,0x2e};
 assert(falcon_wpa2_pmk((const falcon_u8*)"password",8,(const falcon_u8*)"IEEE",4,b));assert(!memcmp(b,pmk,32));
 struct falcon_rtl8723be_pci r;cfg[0]=0xb72310ec;cfg[2]=0x02800001;cfg[4]=0x12345004;cfg[5]=2;assert(falcon_rtl8723be_probe(readcfg,0,1,0,&r));assert(r.memory_bar==0x212345000ull);
 struct falcon_wifi_link l={0};falcon_u8 ap[6]={2,1,2,3,4,5},sta[6]={2,6,7,8,9,10},nonce[32]={1},rsn[22],frame[128];assert(falcon_wpa_station_rsn(rsn,sizeof rsn)==22);assert(falcon_wifi_link_begin(&l,pmk,ap,sta,nonce,(const falcon_u8*)"IEEE",4,rsn,22,frame,sizeof frame)==30);assert(!falcon_wifi_link_m4_sent(&l));falcon_wifi_link_end(&l);
 puts("PASS: AES-128 known answer, WPA2 PMK known answer, mock PCI BAR and controlled-port gate (no RF test)");
 return 0;
}
