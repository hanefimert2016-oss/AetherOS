/* MP3 Layer III decoding runs in the same isolated CPL3 worker as Wuffs.
 * The only persistent state is a bounded opaque byte array, never pointers. */
#ifndef FALCO_MP3_DECODE_H
#define FALCO_MP3_DECODE_H
#include "falco_mp3_abi.h"
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#define MINIMP3_IMPLEMENTATION
#include "../third_party/minimp3/minimp3.h"
_Static_assert(sizeof(mp3dec_t)<=FM3_STATE,"MP3 state fits ABI");
static int falco_mp3_decode(const fm3_request*r,const unsigned char*p,fm3_result*out){
 out->status=out->consumed=out->frames=out->phase=out->rate=0;
 if(r->magic!=FM3_MAGIC||!r->size||r->size>FM3_INPUT||r->reset>1||r->final>1||r->phase>=48000u)return 0;
 mp3dec_t dec;memset(&dec,0,sizeof dec);
 if(!r->reset)memcpy(&dec,r->state,sizeof dec);else mp3dec_init(&dec);
 unsigned phase=r->reset?0:r->phase,rate=r->reset?0:r->rate,at=0,total=0;
 short pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
 for(unsigned budget=0;budget<64&&at<r->size&&total+6912u<=FM3_FRAMES;budget++){
  unsigned remain=r->size-at;if(!r->final&&remain<4096u)break;
  mp3dec_frame_info_t info={0};
  int count=mp3dec_decode_frame(&dec,p+at,(int)remain,pcm,&info);
  if(info.frame_bytes<=0||(unsigned)info.frame_bytes>remain)break;
  if(!count&&!r->final&&(unsigned)info.frame_bytes>remain-4096u)break;
  at+=(unsigned)info.frame_bytes;
  if(!count)continue;
  if(count<0||count>1152||info.layer!=3||(info.channels!=1&&info.channels!=2)||info.hz<8000||info.hz>48000)return 0;
  if(rate!=(unsigned)info.hz){rate=(unsigned)info.hz;phase=0;}
  for(int j=0;j<count;j++){
   phase+=48000u;
   while(phase>=rate){phase-=rate;if(total>=FM3_FRAMES)return 0;
    out->pcm[2u*total]=pcm[j*info.channels];
    out->pcm[2u*total+1u]=pcm[j*info.channels+info.channels-1];total++;}
  }
 }
 if(!at)return 0;
 memset(out->state,0,sizeof out->state);memcpy(out->state,&dec,sizeof dec);
 out->consumed=at;out->frames=total;out->phase=phase;out->rate=rate;out->status=FM3_OK;return 1;
}
#endif
