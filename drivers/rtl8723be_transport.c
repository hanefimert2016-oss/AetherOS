/* Original FalconOS experimental implementation of RTL8723BE register
 * operations. Numeric hardware facts reviewed against public hardware
 * references listed in docs/RTL8723BE-TRANSPORT.md. No Linux code imported.
 * No PCI bus-master enable, no automatic MMIO access at boot. */
#include "rtl8723be_transport.h"
typedef falcon_u8 u8; typedef falcon_u16 u16; typedef falcon_u32 u32; typedef falcon_u64 u64; typedef falcon_size sz;
enum { MCU=0x80, PAGE=0x82, CPU=0x03, WRAPPER=0x1d, WINDOW=0x1000, PAGE_BYTES=4096, FW_HEADER=32 };
enum { DOWNLOAD=1, START=2, CHECK=4, INITIALIZED=64, RAM_RUNNING=128 };
static unsigned word(const u8*p){return p[0]|((unsigned)p[1]<<8);}
int falcon_rtl_fw_validate(const u8*p,sz n){
 return p&&n==31762&&word(p)==0x5301&&word(p+4)==36&&word(p+12)==n-FW_HEADER;
}
static int edit(struct falcon_rtl_io*i,u32 off,u8 clear,u8 set){
 u8 v;if(!i->read8(i->ctx,off,&v)||v==255)return 0;
 /* Acknowledge checksum report only on explicit request. */
 if(off==MCU)v&=(u8)~CHECK;
 return i->write8(i->ctx,off,(u8)((v&~clear)|set));
}
static int restart(struct falcon_rtl_io*i){
 if(!edit(i,WRAPPER,1,0)||!edit(i,CPU,4,0))return 0;
 i->delay_us(i->ctx,50);
 return edit(i,WRAPPER,0,1)&&edit(i,CPU,0,4);
}
static int poll(struct falcon_rtl_io*i,u8 mask,unsigned loops,u32 interval){
 while(loops--){u8 v;if(!i->read8(i->ctx,MCU,&v)||v==255)return -1;if((v&mask)==mask)return 1;i->delay_us(i->ctx,interval);}
 return 0;
}
static int fw_fail(struct falcon_rtl_io*i,int why){
 /* Best effort: disarm download and stop MCU; caller must reset the board. */
 (void)edit(i,MCU,DOWNLOAD|START,0);(void)edit(i,CPU,4,0);i->prepared=0;return why;
}
int falcon_rtl_fw_upload(struct falcon_rtl_io*i,const u8*image,sz n){
 if(!falcon_rtl_fw_validate(image,n))return FALCON_RTL_FW_BAD_IMAGE;
 if(!i||!i->prepared||!i->dma_stopped||!i->read8||!i->write8||!i->write32||!i->delay_us)return FALCON_RTL_FW_NOT_PREPARED;
 u8 status;
 if(!i->read8(i->ctx,MCU,&status)||status==255)return fw_fail(i,FALCON_RTL_FW_IO);
 if(status&RAM_RUNNING){
  if(!restart(i)||!i->write8(i->ctx,MCU,0))return fw_fail(i,FALCON_RTL_FW_IO);
 }
 if(!edit(i,CPU,0,4)||!edit(i,MCU,START|INITIALIZED,DOWNLOAD|CHECK)||!edit(i,PAGE,8,0))
  return fw_fail(i,FALCON_RTL_FW_IO);
 const u8 *body=image+FW_HEADER;sz bytes=n-FW_HEADER;
 for(sz pos=0;pos<bytes;){
  unsigned page=(unsigned)(pos/PAGE_BYTES);if(page>=8||!edit(i,PAGE,7,(u8)page))return fw_fail(i,FALCON_RTL_FW_IO);
  sz end=pos+PAGE_BYTES;if(end>bytes)end=bytes;u32 reg=WINDOW;
  while(end-pos>=4){u32 v=(u32)body[pos]|((u32)body[pos+1]<<8)|((u32)body[pos+2]<<16)|((u32)body[pos+3]<<24);
   if(!i->write32(i->ctx,reg,v))return fw_fail(i,FALCON_RTL_FW_IO);
   pos+=4;reg+=4;
  }
  if(pos<end){u32 tail=0;unsigned shift=0;while(pos<end){tail|=(u32)body[pos++]<<shift;shift+=8;}if(!i->write32(i->ctx,reg,tail))return fw_fail(i,FALCON_RTL_FW_IO);}
 }
 if(!edit(i,MCU,DOWNLOAD,0)||!i->write8(i->ctx,MCU+1,0))return fw_fail(i,FALCON_RTL_FW_IO);
 int c=poll(i,CHECK,2000,50);if(c!=1)return fw_fail(i,c<0?FALCON_RTL_FW_IO:FALCON_RTL_FW_CHECKSUM);
 if(!edit(i,MCU,INITIALIZED,START)||!restart(i))return fw_fail(i,FALCON_RTL_FW_IO);
 c=poll(i,INITIALIZED,1000,1000);if(c!=1)return fw_fail(i,c<0?FALCON_RTL_FW_IO:FALCON_RTL_FW_TIMEOUT);
 return FALCON_RTL_FW_OK;
}
/* Channel changes are gated on a verified board calibration, exclusive
 * radio access, and an externally established regulatory channel mask.
 * This is not the board-specific calibration or antenna-selection code. */
int falcon_rtl_rf_channel(struct falcon_rtl_io*i,unsigned path,unsigned channel,u16 allowed){
 if(!i||!i->prepared||!i->dma_stopped||!i->rf_calibrated||!i->read_rf||!i->write32||!i->delay_us||path>1||channel<1||channel>13||!(allowed&(1u<<(channel-1))))return 0;
 u32 old;if(!i->read_rf(i->ctx,path,0x18,&old)||old>0xfffffu)return 0;
 u32 v=(old&~0x3ffu)|channel;
 if(!i->write32(i->ctx,path?0x844u:0x840u,(0x18u<<20)|v))return 0;
 i->delay_us(i->ctx,1000);u32 after;
 if(!i->read_rf(i->ctx,path,0x18,&after)||after!=v){i->rf_calibrated=0;return 0;}
 return 1;
}
static int region(u64 base,u64 size,unsigned alignment){return base>=0x100000u&&base<0x100000000ull&&size&&size<=0x100000000ull-base&&!(base&(alignment-1u));}
static int overlap(u64 a,u64 an,u64 b,u64 bn){return a<b+bn&&b<a+an;}
int falcon_rtl_tx_ring(struct falcon_rtl_tx_desc*d,u64 bus,unsigned count){
 if(!d||count<2||count>256||!region(bus,(u64)count*64,256))return 0;
 for(unsigned j=0;j<count;j++){for(unsigned k=0;k<16;k++)d[j].w[k]=0;d[j].w[12]=(u32)(bus+(u64)((j+1)%count)*64);}
 return 1;
}
int falcon_rtl_tx_prepare(struct falcon_rtl_tx_desc*d,u64 payload,unsigned bytes,unsigned queue,unsigned rate,unsigned seq){
 if(!d||d->w[0]>>31||!region(d->w[12],64,64)||bytes<24||bytes>4095||!region(payload,bytes,4)||queue>31||rate>11||seq>4095)return 0;
 u32 next=d->w[12];for(unsigned k=0;k<16;k++)d->w[k]=0;
 d->w[0]=(u32)bytes|(40u<<16)|(3u<<26);
 d->w[1]=queue<<8;d->w[3]=1u<<8;d->w[4]=rate;d->w[7]=bytes;d->w[9]=seq<<12;d->w[10]=(u32)payload;d->w[12]=next;return 1;
}
int falcon_rtl_tx_publish(volatile struct falcon_rtl_tx_desc*d){
 if(!d||d->w[0]>>31||!(d->w[0]&0xffffu)||!region(d->w[10],d->w[0]&0xffffu,4))return 0;
 __atomic_thread_fence(__ATOMIC_RELEASE);d->w[0]|=0x80000000u;return 1;
}
int falcon_rtl_rx_rearm(volatile struct falcon_rtl_rx_desc*d,u64 buf,unsigned bytes,int end){
 if(!d||(d->w[0]>>31)||bytes<256||bytes>0x3fffu||!region(buf,bytes,4))return 0;
 for(unsigned k=0;k<8;k++)d->w[k]=0;
 d->w[6]=(u32)buf;__atomic_thread_fence(__ATOMIC_RELEASE);d->w[0]=0x80000000u|(end?0x40000000u:0)|bytes;return 1;
}
int falcon_rtl_rx_ring(struct falcon_rtl_rx_desc*d,u64 descriptors,unsigned count,u64 buffers,unsigned stride){
 if(!d||count<2||count>256||stride<256||stride>0x3fffu||(stride&3)||!region(descriptors,(u64)count*32,256)||!region(buffers,(u64)count*stride,4)||overlap(descriptors,(u64)count*32,buffers,(u64)count*stride))return 0;
 for(unsigned j=0;j<count;j++){for(unsigned k=0;k<8;k++)d[j].w[k]=0;if(!falcon_rtl_rx_rearm(&d[j],buffers+(u64)j*stride,stride,j==count-1))return 0;}
 return 1;
}
int falcon_rtl_rx_result(const volatile struct falcon_rtl_rx_desc*d,unsigned cap,unsigned*offset,unsigned*length){
 if(!d||!offset||!length)return -1;
 u32 s=d->w[0];if(s>>31)return 0;__atomic_thread_fence(__ATOMIC_ACQUIRE);
 unsigned bytes=s&0x3fffu,skip=((s>>16)&15u)*8u+((s>>24)&3u);
 /* CRC/ICV failures, segmented packets, and non-frame status reports. */
 if((s&0xc000u)||(s&0x30000000u)!=0x30000000u||(d->w[2]&(1u<<28))||bytes<28||skip>cap||bytes>cap-skip)return -1;
 *offset=skip;*length=bytes-4;return 1;
}
/* Only while the caller has positively stopped all PCIe DMA engines.
 * Program all seven TX queues and RX, never enable bus mastering here.
 * On failure the entire controller must remain stopped and be reset. */
int falcon_rtl_dma_set_bases(struct falcon_rtl_io*i,const u64 tx[7],u64 rx){
 if(!i||!i->prepared||!i->dma_stopped||!i->write32||!tx||!region(rx,32,256))return 0;
 for(unsigned q=0;q<7;q++)if(!region(tx[q],64,256)||tx[q]==rx)return 0;
 for(unsigned q=0;q<7;q++)for(unsigned k=0;k<q;k++)if(tx[q]==tx[k])return 0;
 for(unsigned q=0;q<7;q++)if(!i->write32(i->ctx,0x308u+8u*q,(u32)tx[q])){i->prepared=0;return 0;}
 if(!i->write32(i->ctx,0x340u,(u32)rx)){i->prepared=0;return 0;}return 1;
}
