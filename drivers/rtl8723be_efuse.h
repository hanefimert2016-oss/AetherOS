#ifndef FALCON_RTL8723BE_EFUSE_H
#define FALCON_RTL8723BE_EFUSE_H
/* Original bounded decoder for the RTL8723BE 256-byte physical Wi-Fi
 * eFuse bank / 512-byte logical map. No write or programming interface. */
typedef __UINT8_TYPE__ re_u8;
typedef int (*rtl_efuse_read_fn)(void*,unsigned,re_u8*);
enum rtl_efuse_result { RE_OK=0,RE_IO,RE_TRUNCATED,RE_SECTION,RE_NO_END };
static inline int rtl_efuse_decode(rtl_efuse_read_fn rd,void*ctx,re_u8*rom,unsigned *at){
 if(!rd||!rom||!at)return RE_IO;
 for(unsigned i=0;i<512;i++)rom[i]=255;
 unsigned p=0;
 while(p<256){
  re_u8 h;*at=p;
  if(!rd(ctx,p++,&h))return RE_IO;
  if(h==255)return RE_OK;
  unsigned section=h>>4,mask=h&15u;
  if((h&31u)==15u){
   if(p==256)return RE_TRUNCATED;
   re_u8 ext;
   *at=p;
   if(!rd(ctx,p++,&ext))return RE_IO;
   section=((h>>5)&7u)|((ext>>4)<<3);
   mask=ext&15u;
   /* An empty extension is padding, not the bank terminator. */
   if(mask==15)continue;
  }
  if(section>=64)return RE_SECTION;
  for(unsigned j=0;j<4;j++){
   if(mask&(1u<<j))continue;
   if(256-p<2)return RE_TRUNCATED;
   unsigned off=section*8+2*j;
   *at=p;
   if(!rd(ctx,p++,&rom[off]))return RE_IO;
   *at=p;
   if(!rd(ctx,p++,&rom[off+1]))return RE_IO;
  }
 }
 return RE_NO_END;
}
#endif
