#ifndef FALCON_MEDIA_FORMAT_H
#define FALCON_MEDIA_FORMAT_H
#include "falcon.h"
#define FVID_MAX_W 320u
#define FVID_MAX_H 180u
#define FVID_HEADER 24u
typedef struct {u32 w,h,fps,frames,frame_bytes;} fvid_info;
typedef struct {u32 offset,bytes,channels,rate;} fwav_info;
static inline u16 fm_le16(const u8*p){return (u16)(p[0]|((u16)p[1]<<8));}
static inline u32 fm_le32(const u8*p){return (u32)p[0]|((u32)p[1]<<8)|((u32)p[2]<<16)|((u32)p[3]<<24);}
static inline bool fm_four(const u8*p,const char*s){return p[0]==(u8)s[0]&&p[1]==(u8)s[1]&&p[2]==(u8)s[2]&&p[3]==(u8)s[3];}
/* Uncompressed RGB565 little-endian, exact file length, no execution. */
static inline bool fvid_parse(const u8*p,u32 n,u32 file_size,fvid_info*out){
 if(!p||!out||n<FVID_HEADER||!fm_four(p,"FVID")||p[4]!='1'||p[5]||p[6]||p[7])return false;
 u32 w=fm_le16(p+8),h=fm_le16(p+10),fps=fm_le16(p+12),frames=fm_le32(p+16);
 if(!w||w>FVID_MAX_W||!h||h>FVID_MAX_H||!fps||fps>24u||!frames||fm_le16(p+14)||fm_le32(p+20))return false;
 u32 frame=w*h*2u;
 if((u64)frame*frames+FVID_HEADER!=file_size)return false;
 *out=(fvid_info){w,h,fps,frames,frame};return true;
}
/* RIFF/WAVE PCM 48kHz, mono/stereo, signed 16-bit samples. Bounded header
 * traversal, complete chunk boundaries, no unchecked size arithmetic. */
static inline bool fwav_parse(const u8*p,u32 n,u32 file_size,fwav_info*out){
 if(!p||!out||n<12||file_size<12||!fm_four(p,"RIFF")||!fm_four(p+8,"WAVE")||(u64)fm_le32(p+4)+8u!=file_size)return false;
 bool fmt=false;u32 ch=0,align=0;
 for(u32 pos=12u,k=0;k<128u&&pos<=n&&n-pos>=8u;k++){
  u32 len=fm_le32(p+pos+4),at=pos+8u;
  if(at>file_size||len>file_size-at)return false;
  if(fm_four(p+pos,"fmt ")){
   if(fmt||len<16||n-at<16)return false;
   ch=fm_le16(p+at+2);align=fm_le16(p+at+12);
   if(fm_le16(p+at)!=1||!(ch==1u||ch==2u)||fm_le32(p+at+4)!=48000u||fm_le16(p+at+14)!=16u||align!=2u*ch||fm_le32(p+at+8)!=48000u*align)return false;
   fmt=true;
  }else if(fm_four(p+pos,"data")){
   if(!fmt||!len||len%align)return false;
   *out=(fwav_info){at,len,ch,48000u};return true;
  }
  u64 next=(u64)at+len+(len&1u);if(next>n||next>file_size)return false;pos=(u32)next;
 }
 return false;
}
#endif
