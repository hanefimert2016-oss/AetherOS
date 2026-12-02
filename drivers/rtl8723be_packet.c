/* Real RTL8723BE descriptor-backed MPDU transport. No activation routine. */
#include "rtl8723be_packet.h"
typedef falcon_u8 U;typedef falcon_size N;typedef falcon_u32 W;
static void copy(U*d,const U*s,N n){while(n--)*d++=*s++;}
static int live(struct falcon_rtl_packets*p){
 return p&&p->attached&&!p->failed&&p->pool&&p->pool->initialized&&p->pool->allocated==16&&p->live(p->ctx);
}
int falcon_rtl_packets_attach(struct falcon_rtl_packets*p,struct falcon_rtl_dma_pool*pool,void*ctx,int(*is_live)(void*),int(*kick)(void*,unsigned)){
 if(!p||!pool||!pool->initialized||pool->allocated!=16||!is_live||!kick||p->attached)return 0;
 struct falcon_rtl_packets v={0};v.pool=pool;v.ctx=ctx;v.live=is_live;v.kick=kick;v.attached=1;*p=v;return 1;
}
int falcon_rtl_packets_tx(struct falcon_rtl_packets*p,const U*f,N n){
 if(!live(p)||!f||n<24||n>FALCON_RTL_DMA_BUFSIZE||(f[0]&3))return 0;
 unsigned type=f[0]&12u;if(type!=0&&type!=8)return 0;
 /* Hardware BAR queue order BCN,HIGH,MGMT,VO,VI,BE,BK.
  * 802.11 management uses firmware queue 0x12; legacy data uses BE 0.
  * Software CCMP: descriptor security field stays NONE. */
 unsigned q=type==0?2:5,slot=p->tx[q],qsel=type==0?0x12:0;
 struct falcon_rtl_tx_desc*d=p->pool->regions[q].cpu;
 volatile struct falcon_rtl_tx_desc*v=&d[slot];
 if(v->w[0]&0x80000000u)return 0;
 __atomic_thread_fence(__ATOMIC_ACQUIRE);
 struct falcon_rtl_dma_region*buf=&p->pool->regions[8+q];
 N off=(N)slot*FALCON_RTL_DMA_BUFSIZE;
 if(off+n>buf->length)return 0;
 unsigned seq=((unsigned)f[22]|((unsigned)f[23]<<8))>>4;
 if(!falcon_rtl_tx_prepare(&d[slot],buf->bus+off,(unsigned)n,qsel,0,seq))return 0;
 copy((U*)buf->cpu+off,f,n);
 if(f[4]&1)d[slot].w[0]|=1u<<24;
 if(!falcon_rtl_tx_publish(v))return 0;
 p->tx[q]=(slot+1)%FALCON_RTL_DMA_COUNT;
 if(!p->kick(p->ctx,q)){p->failed=1;return 0;}
 return 1;
}
int falcon_rtl_packets_rx(struct falcon_rtl_packets*p,U*out,N cap,N*n,falcon_i16*rssi){
 if(!live(p)||!out||!n||!rssi)return -1;
 *n=0;*rssi=-32768; /* PHY RSSI is unknown, never invent signal strength. */
 struct falcon_rtl_rx_desc*d=p->pool->regions[7].cpu;
 struct falcon_rtl_dma_region*b=&p->pool->regions[15];
 unsigned slot=p->rx,skip,len;
 int got=falcon_rtl_rx_result(&d[slot],FALCON_RTL_DMA_BUFSIZE,&skip,&len);
 if(!got)return 0;
 p->rx_completed++;p->rx_last_desc=d[slot].w[0];
 if(d[slot].w[0]&0xc000u)p->rx_crc++;
 if(d[slot].w[2]&(1u<<28))p->rx_reports++;
 N off=(N)slot*FALCON_RTL_DMA_BUFSIZE;
 if(got>0&&len<=cap&&off+skip+len<=b->length){
  copy(out,(U*)b->cpu+off+skip,len);*n=len;p->rx_good++;
 }else p->rx_dropped++;
 if(!falcon_rtl_rx_rearm(&d[slot],b->bus+off,FALCON_RTL_DMA_BUFSIZE,slot==FALCON_RTL_DMA_COUNT-1)){p->failed=1;return -1;}
 p->rx=(slot+1)%FALCON_RTL_DMA_COUNT;
 return 1;
}
