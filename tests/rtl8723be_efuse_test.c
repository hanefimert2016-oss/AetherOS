#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../drivers/rtl8723be_efuse.h"
static re_u8 raw[256],rom[512];
static unsigned bad=999;
static int read_byte(void*ctx,unsigned a,re_u8*out){
 (void)ctx;assert(a<256);if(a==bad)return 0;*out=raw[a];return 1;
}
int main(void){
 unsigned at;
 memset(raw,255,sizeof raw);
 raw[0]=0x0e;raw[1]=0x29;raw[2]=0x81;
 /* section 24 (0xc0), word 1 at c2/c3 */
 raw[3]=0x0f;raw[4]=0x3d;raw[5]=0x12;raw[6]=0x40;
 /* empty extended header, then a later update to section zero */
 raw[7]=0x0f;raw[8]=0xff;
 raw[9]=0x0e;raw[10]=0x29;raw[11]=0x81;
 assert(rtl_efuse_decode(read_byte,0,rom,&at)==RE_OK);
 assert(rom[0]==0x29&&rom[1]==0x81&&rom[0xc2]==0x12&&rom[0xc3]==0x40);
 assert(rom[0xc4]==255&&at==12);
 bad=6;assert(rtl_efuse_decode(read_byte,0,rom,&at)==RE_IO&&at==6);bad=999;
 memset(raw,0x1f,sizeof raw);raw[255]=0x0e;
 assert(rtl_efuse_decode(read_byte,0,rom,&at)==RE_TRUNCATED);
 memset(raw,0x1f,sizeof raw);assert(rtl_efuse_decode(read_byte,0,rom,&at)==RE_NO_END);
 puts("PASS: RTL8723BE eFuse bounded decoding, extended sections, padding, updates and failures");
 return 0;
}
