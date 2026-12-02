/* QEMU ICH AC97: bounded nonblocking 48 kHz stereo PCM diagnostic.
 * No physical DMA/HDA is enabled by this path. */
#include "qemu_pci_io.h"
typedef struct __attribute__((packed)){u32 addr;u16 count,flags;} pcm_bd;
static pcm_bd bdl[32] __attribute__((aligned(128)));
static short wave[48000] __attribute__((aligned(128)));
static bool unsafe,success;
static const char*status="AC97 PCM test not run";
static enum {AUDIO_IDLE,AUDIO_RESET,AUDIO_CODEC,AUDIO_PLAY} stage;
static u32 a,started;
static u16 nam,nabm,old,vol,pcm;
const char*audio_pcm_status(void){return status;}
bool audio_pcm_start(void){
 if(unsafe){status="AC97 DMA shutdown failed; reboot required";return false;}
 if(stage!=AUDIO_IDLE)return true;
 success=false;
 if(!qp_find(0x24158086u,0x040100u,&a)){status="No admitted QEMU AC97; physical HDA not supported";return false;}
 qp_log("\nAC97:BDF ");qp_hex(a);qp_log(" NAM ");qp_hex(qp_cfg(a,0x10));qp_log(" NABM ");qp_hex(qp_cfg(a,0x14));qp_log("\n");
 if(!qp_iobar(a,0x10,256,&nam)||!qp_iobar(a,0x14,64,&nabm)){
  status="No admitted QEMU AC97; physical HDA not supported";return false;}
 if(!qp_dma32(bdl,sizeof bdl,128)||!qp_dma32(wave,sizeof wave,128)){status="AC97 DMA range rejected";return false;}
 old=(u16)qp_cfg(a,4);qp_cmd(a,(old|1u)&~4u);
 outb(nabm+0x1b,0);outb(nabm+0x1b,2);
 started=pit_ms();stage=AUDIO_RESET;status="AC97 resetting...";
 return true;
}
static void playback_begin(void){
 vol=inw(nam+2);pcm=inw(nam+0x18);
 outw(nam+2,0x0808);outw(nam+0x18,0x0808);
 u32 phase=0;
 for(u32 i=0;i<24000u;i++){
  phase=(phase+523u)%48000u;
  i32 tri=(phase<24000u?(i32)phase:48000-(i32)phase)-12000;
  i32 env=i<480u?(i32)i:i>=23520u?23999-(i32)i:480;
  short s=(short)(tri*env/1920);wave[2*i]=s;wave[2*i+1]=s;
 }
 k_memset(bdl,0,sizeof bdl);
 bdl[0]=(pcm_bd){(u32)(uintptr_t)wave,24000,0};
 bdl[1]=(pcm_bd){(u32)(uintptr_t)(wave+24000),24000,0x8000};
 qp_out(nabm+0x10,(u32)(uintptr_t)bdl);
 outb(nabm+0x15,1);outw(nabm+0x16,0x1c);
 qp_barrier();qp_cmd(a,old|5u|0x400u);outb(nabm+0x1b,1);
 started=pit_ms();stage=AUDIO_PLAY;status="AC97 playing test tone...";
}
void audio_pcm_poll(void){
 if(stage==AUDIO_IDLE)return;
 u32 elapsed=pit_ms()-started;
 if(stage==AUDIO_RESET){
  if(inb(nabm+0x1b)&2u){
   if(elapsed>=200u){qp_cmd(a,old&~4u);unsafe=true;stage=AUDIO_IDLE;status="AC97 reset timed out";}
   return;
  }
  qp_out(nabm+0x2c,2u);started=pit_ms();stage=AUDIO_CODEC;status="AC97 waiting for codec...";
  return;
 }
 if(stage==AUDIO_CODEC){
  if(!(qp_in(nabm+0x30)&0x100u)){
   if(elapsed>=400u){qp_cmd(a,old&~4u);stage=AUDIO_IDLE;status="AC97 codec not responding";}
   return;
  }
  u16 vid=inw(nam+0x7c);
  if(!vid||vid==0xffffu){qp_cmd(a,old&~4u);stage=AUDIO_IDLE;status="AC97 codec not responding";return;}
  playback_begin();return;
 }
 u16 sr=inw(nabm+0x16);
 bool done=(sr&7u)==7u&&inb(nabm+0x14)==1u&&inw(nabm+0x18)==0;
 if(!done&&!(sr&16u)&&elapsed<2500u)return;
 qp_log("AC97:SR ");qp_hex(sr);qp_log(" CIV ");qp_hex(inb(nabm+0x14));qp_log(" PICB ");qp_hex(inw(nabm+0x18));qp_log("\n");
 outb(nabm+0x1b,0);
 if((inb(nabm+0x1b)&1u)||!(inw(nabm+0x16)&1u)){unsafe=true;done=false;}
 outw(nam+2,vol);outw(nam+0x18,pcm);qp_cmd(a,old&~4u);
 success=done;stage=AUDIO_IDLE;
 status=unsafe?"AC97 DMA shutdown failed; reboot required":done?"AC97: PCM DMA consumed both buffers":"AC97: PCM playback did not complete";
}
bool audio_pcm_test(void){
 if(!audio_pcm_start())return false;
 while(stage!=AUDIO_IDLE){audio_pcm_poll();if(stage!=AUDIO_IDLE)pit_sleep(10);}
 return success;
}
