#include "media_format.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void le32(u8*p,u32 n){for(u32 k=0;k<4;k++)p[k]=(u8)(n>>(8*k));}
int main(void){
 u8 v[24]={'F','V','I','D','1',0,0,0,160,0,90,0,12,0,0,0,30,0,0,0};fvid_info f;
 assert(fvid_parse(v,24,24+160*90*2*30,&f)&&f.frames==30&&f.fps==12&&f.frame_bytes==28800);
 assert(!fvid_parse(v,23,24+160*90*2*30,&f));
 assert(!fvid_parse(v,24,24+160*90*2*30-1,&f));
 le32(v+16,0xffffffffu);assert(!fvid_parse(v,24,24,&f));
 u8 w[44]={'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,2,0,0x80,0xbb,0,0,0,0,0,0,4,0,16,0,'d','a','t','a'};
 le32(w+4,36+96000);le32(w+28,192000);le32(w+40,96000);fwav_info a;
 assert(fwav_parse(w,44,96044,&a)&&a.offset==44&&a.bytes==96000&&a.channels==2);
 assert(!fwav_parse(w,43,96044,&a));assert(!fwav_parse(w,44,96043,&a));
 w[34]=8;assert(!fwav_parse(w,44,96044,&a));
 puts("PASS: exact RGB565 video framing and PCM WAV validation, malformed lengths rejected");return 0;
}