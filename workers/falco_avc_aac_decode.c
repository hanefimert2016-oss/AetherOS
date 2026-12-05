/* Actual H264 Baseline and AAC-LC decoding, with all variable-length
 * bitstream work performed inside an isolated user-space arena. */
#include "falco_avc_aac_abi.h"
#include "falco_adts.h"
#include "h264bsd_decoder.h"
#include "aacdec.h"
#include <stdlib.h>
#include <string.h>
static unsigned clamp(int x){return x<0?0u:x>255?255u:(unsigned)x;}
static int copy_yuv(storage_t*d,const u8*p,u8*dst,unsigned ew,unsigned eh){
 unsigned sw=h264bsdPicWidth(d)*16u,sh=h264bsdPicHeight(d)*16u,flag,x,w,y,h;
 if(!sw||sw>FAVC_MAX_W||!sh||sh>((FAVC_MAX_H+15u)&~15u))return 0;
 h264bsdCroppingParams(d,&flag,&x,&w,&y,&h);if(!flag){x=y=0;w=sw;h=sh;}
 if(!w||w>FAVC_MAX_W||!h||h>FAVC_MAX_H||x>sw||w>sw-x||y>sh||h>sh-y||w!=ew||h!=eh)return 0;
 const u8*U=p+sw*sh,*V=U+sw*sh/4u;
 for(unsigned j=0;j<h;j++)for(unsigned i=0;i<w;i++){
  unsigned a=x+i,b=y+j;int Y=(int)p[b*sw+a]-16,u=(int)U[(b/2u)*(sw/2u)+a/2u]-128,v=(int)V[(b/2u)*(sw/2u)+a/2u]-128;
  unsigned r=clamp((298*Y+409*v+128)>>8),g=clamp((298*Y-100*u-208*v+128)>>8),bl=clamp((298*Y+516*u+128)>>8);
  unsigned z=((r>>3)<<11)|((g>>2)<<5)|(bl>>3),at=(j*w+i)*2u;
  dst[at]=(u8)z;dst[at+1]=(u8)(z>>8);
 }
 return 1;
}
static int pop_picture(storage_t*d,const favc_request*r,favc_result*out,unsigned*count){
 unsigned id,isidr,err;u8*p;
 for(unsigned j=0;j<=FAVC_MAX_GOP&&(p=h264bsdNextOutputPicture(d,&id,&isidr,&err))!=0;j++){
  unsigned id=(*count)++;
  if(id<r->target)continue;
  if(out->frames>=favc_count(r)||err||!copy_yuv(d,p,out->rgb565+out->frames*r->w*r->h*2u,r->w,r->h))return -1;
  out->frames++;
  if(out->frames==favc_count(r))return 1;
 }return 0;
}
int falco_avc_decode(const favc_request*r,const unsigned char*p,favc_result*out){
 out->status=out->width=out->height=out->frames=0;
 if(r->magic!=FAVC_MAGIC||!r->bytes||r->bytes>FAVC_INPUT||r->target>FAVC_MAX_GOP||favc_count(r)>favc_batch_limit(r->w,r->h)||favc_count(r)-1u>FAVC_MAX_GOP-r->target)return 0;
 storage_t*d=h264bsdAlloc();u8*input=malloc(r->bytes);if(!d||!input){free(d);free(input);return 0;}
 memcpy(input,p,r->bytes);memset(d,0,sizeof *d);
 if(h264bsdInit(d,1)!=0){free(input);h264bsdFree(d);return 0;}
 unsigned at=0,count=0,stalled=0;int success=0;
 for(unsigned i=0;i<4096&&at<r->bytes;i++){
  unsigned used=0,ret=h264bsdDecode(d,input+at,r->bytes-at,0,&used);
  if(used>r->bytes-at||ret==H264BSD_ERROR||ret==H264BSD_PARAM_SET_ERROR||ret==H264BSD_MEMALLOC_ERROR)goto end;
  if(ret==H264BSD_HDRS_RDY){
   if(h264bsdProfile(d)!=66u||h264bsdPicWidth(d)>(FAVC_MAX_W+15u)/16u||h264bsdPicHeight(d)>(FAVC_MAX_H+15u)/16u)goto end;
  }else if(ret==H264BSD_PIC_RDY){int result=pop_picture(d,r,out,&count);if(result){success=result>0;goto end;}}
  if(!used){if(++stalled>4u)goto end;}else stalled=0;at+=used;
 }
 if(at==r->bytes&&h264bsdPicWidth(d)&&h264bsdPicHeight(d)){h264bsdFlushBuffer(d);success=pop_picture(d,r,out,&count)>0;}
end:
 h264bsdShutdown(d);h264bsdFree(d);free(input);if(success&&out->frames==favc_count(r)){out->width=r->w;out->height=r->h;out->status=FAVC_OK;return 1;}out->status=out->frames=0;return 0;
}
int falco_aac_decode(const faac_request*r,const unsigned char*input,faac_result*out){
 out->status=out->consumed=out->last_offset=out->frames=0;
 if(r->magic!=FAAC_MAGIC||!r->bytes||r->bytes>FAAC_INPUT||r->skip_first>1u)return 0;
 HAACDecoder dec=AACInitDecoder();if(!dec)return 0;
 unsigned at=0,total=0,phase=0,prev_rate=0,last=0;short pcm[2048];int ok=0;
 for(unsigned j=0;j<64&&at<r->bytes&&total+1200u<=FAAC_MAX_FRAMES;j++){
  unsigned len,rate,ch;if(!falco_adts_header(input+at,r->bytes-at,&len,&rate,&ch)||len>r->bytes-at)break;
  unsigned char*in=(unsigned char*)input+at;int left=(int)len;
  if(AACDecode(dec,&in,&left,pcm)!=ERR_AAC_NONE||left!=0)goto end;
  AACFrameInfo info;AACGetLastFrameInfo(dec,&info);
  if(info.profile!=AAC_PROFILE_LC||info.bitsPerSample!=16||info.nChans!=(int)ch||info.sampRateOut!=(int)rate||info.outputSamps!=(int)(1024u*ch))goto end;
  if(prev_rate&&prev_rate!=rate)goto end;prev_rate=rate;last=at;at+=len;
  if(j==0&&r->skip_first)continue;
  for(unsigned k=0;k<1024u;k++){phase+=48000u;while(phase>=rate){phase-=rate;if(total>=FAAC_MAX_FRAMES)goto end;
   out->pcm[total*2u]=pcm[k*ch];out->pcm[total*2u+1u]=pcm[k*ch+ch-1u];total++;}}
 }
 if(at&&total){out->frames=total;out->consumed=at;out->last_offset=last;out->status=FAAC_OK;ok=1;}
end: AACFreeDecoder(dec);return ok;
}
