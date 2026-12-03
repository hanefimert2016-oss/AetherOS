/* Original HDA immediate-command + single output-stream PCM driver.
 * Physical DMA is admitted only for a boot-retained exact firmware buffer,
 * mapped UC BAR and inactive remappers. No IOMMU programming or guessed BAR.
 * Analog speaker/headphone/line-out only; no HDMI, DSP, vendor coefficients. */
#include "qemu_pci_io.h"
#include "../boot/falcon_boot_abi.h"
#include "falcon_dmar.h"
extern struct falcon_hda_dma falcon_hda;
typedef struct {u64 addr;u32 bytes,ioc;} hda_bd;
static u8 vm_dma[FALCON_HDA_DMA_BYTES] __attribute__((aligned(4096)));
static u64 base,dma;static u32 pci,sd,started,playing_bytes;
static u16 saved_cmd;static u8 codec,group,dac,pin;
static bool busy,ok,unsafe,physical;
static const char*status="HDA PCM not tested";
static inline u8 r8(u32 o){return *(volatile u8*)(uintptr_t)(base+o);}
static inline u16 r16(u32 o){return *(volatile u16*)(uintptr_t)(base+o);}
static inline u32 r32(u32 o){return *(volatile u32*)(uintptr_t)(base+o);}
static inline void w8(u32 o,u8 v){*(volatile u8*)(uintptr_t)(base+o)=v;}
static inline void w16(u32 o,u16 v){*(volatile u16*)(uintptr_t)(base+o)=v;}
static inline void w32(u32 o,u32 v){*(volatile u32*)(uintptr_t)(base+o)=v;}
static int dmar_read(void*unused,u64 a,u32*v){(void)unused;*v=*(volatile u32*)(uintptr_t)a;return 1;}
static bool remap_ok(void){
 return !physical||!falcon_hda.dmar_count||falcon_dmar_status(falcon_hda.dmar,falcon_hda.dmar_count,dmar_read,0)==FDM_INACTIVE;
}
bool hda_pcm_busy(void){return busy;}
bool hda_pcm_success(void){return ok;}
u32 hda_pcm_frames_played(void){
 if(!busy)return ok?playing_bytes/4u:0;
 if(r8(sd+3)&4u)return playing_bytes/4u;
 u32 n=r32(sd+4);return (n>playing_bytes?playing_bytes:n)/4u;
}
const char*hda_pcm_status(void){return status;}
bool hda_qemu_present(void){u32 a;return qp_find(0x26688086u,0x040300u,&a)||qp_find(0x293e8086u,0x040300u,&a);}
static bool claim(void){
 physical=false;
 if((falcon_hda.flags&FALCON_HDA_DIRECT)&&falcon_hda_valid(&falcon_hda)){
  u32 b= falcon_hda.bdf;pci=((b>>16)<<16)|(((b>>8)&31u)<<11)|((b&7u)<<8);
  base=falcon_hda.bar;dma=falcon_hda.dma;physical=true;
  u32 low=qp_cfg(pci,0x10);u64 observed=low&~15u;if((low&6u)==4u)observed|=(u64)qp_cfg(pci,0x14)<<32;
  if(qp_cfg(pci,0)!=falcon_hda.id||qp_cfg(pci,8)>>8!=0x040300u||observed!=base||!remap_ok())return false;
 }else{
  if(!qp_find(0x26688086u,0x040300u,&pci)&&!qp_find(0x293e8086u,0x040300u,&pci))return false;
  u32 bar=qp_cfg(pci,0x10);if(!bar||(bar&1u)||bar==0xffffffffu)return false;
  base=bar&~15u;if((bar&6u)==4u)base|=(u64)qp_cfg(pci,0x14)<<32;
  if(base<0x10000000u||base>0xffffc000u||!qp_dma32(vm_dma,sizeof vm_dma,4096))return false;dma=(u64)(uintptr_t)vm_dma;
 }
 saved_cmd=(u16)qp_cfg(pci,4);
 if(!(saved_cmd&2u)&&physical)return false;
 if((saved_cmd&4u)&&physical)return false;
 qp_cmd(pci,(saved_cmd|2u|0x400u)&~4u);
 if(((u16)qp_cfg(pci,4)&6u)!=2u)return false;
 return true;
}
static bool wait32(u32 o,u32 mask,u32 value,u32 ms){
 u32 start=pit_ms();for(u32 spin=0;spin<1000000u;spin++){
  if((r32(o)&mask)==value)return true;
  if(pit_ms()-start>=ms)return false;__asm__ volatile("pause");
 }return false;
}
static bool verb(u8 n,u32 payload,u32*result){
 u32 start=pit_ms();
 for(u32 spin=0;r16(0x68)&1u;spin++){if(spin>=100000u||pit_ms()-start>=20u)return false;}
 w16(0x68,2);w32(0x60,((u32)codec<<28)|((u32)n<<20)|payload);w16(0x68,1);
 start=pit_ms();for(u32 spin=0;spin<100000u;spin++){
  u16 s=r16(0x68);if((s&3u)==2u){*result=r32(0x64);w16(0x68,2);return true;}
  if(pit_ms()-start>=20u)break;
 }return false;
}
static bool param(u8 n,u32 key,u32*v){return verb(n,0xf0000u|key,v);}
static bool set12(u8 n,u32 command,u32 value){u32 ignored;return verb(n,(command<<8)|value,&ignored);}
typedef struct{u8 node[8],sel[8],count;} route;
static u32 caps[128];static u8 lower,upper;
static bool path_to_dac(u8 n,route*r,u32 depth){
 if(n<lower||n>=upper||depth>=8)return false;
 for(u32 i=0;i<depth;i++)if(r->node[i]==n)return false;
 r->node[depth]=n;u32 c=caps[n],kind=(c>>20)&15u;
 if(kind==0){if(!(c&1u))return false;u32 pcm;
  if(!param((c&(1u<<4))?n:group,0x0a,&pcm)||!(pcm&(1u<<6))||!(pcm&(1u<<17)))return false;
  r->count=(u8)(depth+1u);return true;
 }
 if(kind!=2&&kind!=3&&kind!=4)return false;
 u32 info;if(!(c&(1u<<8))||!param(n,0x0e,&info))return false;
 u32 count=info&127u;if(!count||count>32u||(info&128u))return false; /* short list only */
 for(u32 j=0;j<count;j+=4){
  u32 list;if(!verb(n,0xf0200u|j,&list))return false;
  for(u32 k=0;k<4&&j+k<count;k++){
   u8 child=(u8)(list>>(8*k));if(child&128u)return false; /* refuse range encodings */
   r->sel[depth]=(u8)(j+k);if(path_to_dac(child,r,depth+1u))return true;
  }
 }
 return false;
}
static bool gain(u8 n,bool output,u8 index){
 u32 c=caps[n],p;if(!(c&(output?4u:2u)))return true;
 if(!param((c&8u)?n:group,output?0x12:0x0d,&p))return false;
 u32 offset=p&127u,steps=(p>>8)&127u,step=((p>>16)&127u)+1u;
 u32 reduce=(48u+step-1u)/step;u32 g=offset>reduce?offset-reduce:0;if(g>steps)g=steps;
 if(!output&&index>15u)return false;
 u32 unused;return verb(n,0x30000u|(output?0xb000u:0x7000u|((u32)index<<8))|g,&unused);
}
static bool configure(route*r,u32 pincap){
 pin=r->node[0];dac=r->node[r->count-1];
 if(!set12(group,0x705,0))return false;
 for(u32 j=0;j<r->count;j++){
  u8 n=r->node[j];u32 c=caps[n],kind=(c>>20)&15u;
  if((c&(1u<<10))&&!set12(n,0x705,0))return false;
  if(j+1<r->count&&kind!=2&&!set12(n,0x701,r->sel[j]))return false;
  if(j+1<r->count&&!gain(n,false,r->sel[j]))return false;
  if(!gain(n,true,0))return false;
 }
 u32 ignored;
 if(!verb(dac,0x20000u|0x11u,&ignored)||!set12(dac,0x706,0x10))return false;
 if(pincap&(1u<<16))if(!set12(pin,0x70c,2))return false;
 return set12(pin,0x707,(pincap&(1u<<3))?0xc0u:0x40u);
}
static bool find_route(u16 states){
 for(u32 cad=0;cad<15;cad++){
  if(!(states&(1u<<cad)))continue;codec=(u8)cad;
  u32 vendor,fg;if(!param(0,0,&vendor)||!vendor||vendor==0xffffffffu||!param(0,4,&fg))continue;
  u32 start=fg>>16,count=fg&255u;if(!start||start+count>128)continue;
  for(u32 g=start;g<start+count;g++){
   group=(u8)g;u32 type,nodes;if(!param(group,5,&type)||(type&127u)!=1u||!param(group,4,&nodes))continue;
   u32 first=nodes>>16,n=nodes&255u;if(!first||!n||first+n>128)continue;
   lower=(u8)first;upper=(u8)(first+n);
   bool valid=true;for(u32 j=first;j<first+n;j++)if(!param((u8)j,9,&caps[j])){valid=false;break;}if(!valid)continue;
   for(u32 pass=0;pass<3;pass++)for(u32 j=first;j<first+n;j++){
    if(((caps[j]>>20)&15u)!=4u)continue;u32 pc,cfg;
    if(!param((u8)j,0x0c,&pc)||!(pc&16u)||!verb((u8)j,0xf1c00u,&cfg)||(cfg>>30)==1u)continue;
    u32 dev=(cfg>>20)&15u;if(dev!=(pass==0?1u:pass==1?2u:0u))continue;
    route r={0};if(path_to_dac((u8)j,&r,0)&&configure(&r,pc))return true;
   }
  }
 }return false;
}
/* PCIe Transaction Pending is read-only. No retries with a still-owned DMA buffer. */
static bool pci_pending_clear(void){
 u32 cfg=qp_cfg(pci,4);if(!(cfg&0x00100000u))return true;
 u32 ptr=qp_cfg(pci,0x34)&0xfcu;u64 seen=0;
 for(u32 k=0;k<48&&ptr;k++){
  if(ptr<0x40||ptr>0xfcu||(seen&(1ull<<(ptr>>2))))return false;
  seen|=1ull<<(ptr>>2);u32 cap=qp_cfg(pci,ptr);
  if((cap&255u)==0x10u){if(ptr>0xf4u)return false;u32 start=pit_ms();
    for(u32 j=0;j<100000u;j++){if(!(qp_cfg(pci,ptr+8)&(1u<<21)))return true;if(pit_ms()-start>=50u)break;}return false;}
  ptr=(cap>>8)&0xfcu;
 }return !ptr;
}
static bool stop_stream(void){
 if(sd){w8(sd,r8(sd)&~2u);for(u32 i=0;i<100000u&&(r8(sd)&2u);i++)__asm__ volatile("pause");}
 qp_cmd(pci,saved_cmd&~4u);
 if((sd&&(r8(sd)&2u))||(qp_cfg(pci,4)&4u)||!pci_pending_clear()){unsafe=true;return false;}
 return true;
}
bool hda_pcm_play(const u8*data,u32 bytes,u32 channels,bool tone){
 if(unsafe||busy)return false;ok=false;sd=0;
 if(!tone&&(!data||(channels!=1u&&channels!=2u)||!bytes||bytes%(channels*2u)||bytes/(channels*2u)>24000u))return false;
 if(!claim()){status="HDA: verified BAR / DMA / ownership unavailable";return false;}
 status="HDA: controller/codec setup failed";
 u32 cap=r16(0),iss=(cap>>8)&15u,oss=(cap>>12)&15u,bss=(cap>>3)&31u;
 if(cap==0xffffu||!oss||iss+oss+bss>30u)goto fail;
 for(u32 j=0;j<iss+oss+bss;j++)if(r8(0x80u+j*32u)&2u)goto fail;
 if((r8(0x4c)&2u)||(r8(0x5c)&2u))goto fail;
 w32(0x20,0);w32(8,r32(8)&~1u);if(!wait32(8,1,0,100))goto fail;pit_sleep(2);
 w32(8,r32(8)|1u);if(!wait32(8,1,1,100))goto fail;pit_sleep(25);
 w32(0x20,0);w8(0x4c,0);w8(0x5c,0);w32(0x70,0);w32(0x74,0);
 if(!find_route(r16(0x0e)&0x7fffu)){status="HDA: no supported analog DAC/pin route";goto fail;}
 sd=0x80u+iss*32u;w8(sd,1);if(!wait32(sd,1,1,100))goto fail;w8(sd,0);if(!wait32(sd,1,0,100))goto fail;
 u32 frames=tone?24000u:bytes/(channels*2u);playing_bytes=frames*4u;
 short*pcm=(short*)(uintptr_t)(dma+4096u);
 if(tone){u32 phase=0;for(u32 i=0;i<frames;i++){phase=(phase+523u)%48000u;i32 triangle=(phase<24000u?(i32)phase:48000-(i32)phase)-12000;short v=(short)(triangle/8);pcm[i*2]=pcm[i*2+1]=v;}}
 else for(u32 i=0;i<frames;i++){u32 at=i*channels*2u;pcm[2*i]=(short)(data[at]|((u16)data[at+1]<<8));pcm[2*i+1]=channels==2?(short)(data[at+2]|((u16)data[at+3]<<8)):pcm[2*i];}
 hda_bd*bd=(void*)(uintptr_t)dma;k_memset(bd,0,4096);
 u32 first=(playing_bytes/2u)&~127u;if(first<128u||playing_bytes-first<128u){status="HDA: PCM chunk too short";goto fail;}
 bd[0]=(hda_bd){dma+4096u,first,0};bd[1]=(hda_bd){dma+4096u+first,playing_bytes-first,1};
 w32(sd+0x08,playing_bytes);w16(sd+0x0c,1);w16(sd+0x12,0x11);w32(sd+0x18,(u32)dma);w32(sd+0x1c,0);
 w8(sd+2,0x10);w8(sd+3,0x1c);
 qp_barrier();if(!remap_ok())goto fail;qp_cmd(pci,saved_cmd|6u|0x400u);if(!(qp_cfg(pci,4)&4u))goto fail;
 w8(sd,2);if(!(r8(sd)&2u))goto fail;
 started=pit_ms();busy=true;status=physical?"HDA: physical PCM output (experimental)":"HDA: virtual PCM output";return true;
fail:
 (void)stop_stream();return false;
}
void hda_pcm_poll(void){
 if(!busy)return;
 u8 st=r8(sd+3);bool done=(st&4u)!=0;u32 elapsed=pit_ms()-started;
 if(!done&&!(st&0x18u)&&elapsed<2000u)return;
 bool stopped=stop_stream();busy=false;ok=done&&!(st&0x18u)&&stopped;
 status=unsafe?"HDA DMA stop not verified; reboot required":ok?"HDA PCM DMA completed":"HDA PCM timeout/error";
 if(stopped){(void)set12(dac,0x706,0);(void)set12(pin,0x707,0);}
}
