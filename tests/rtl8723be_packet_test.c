#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rtl8723be_packet.h"
struct model{unsigned alloc,freed,live,kicks,last;};
static int allocate(void*p,falcon_size n,unsigned a,struct falcon_rtl_dma_region*r){struct model*m=p;r->cpu=aligned_alloc(a,n);if(!r->cpu)return 0;r->bus=0x200000+(falcon_u64)m->alloc++*0x10000;r->length=n;return 1;}
static void release(void*p,struct falcon_rtl_dma_region*r){((struct model*)p)->freed++;free(r->cpu);}
static int live(void*p){return ((struct model*)p)->live;}
static int kick(void*p,unsigned q){struct model*m=p;m->kicks++;m->last=q;return 1;}
int main(void){
 struct model m={0};struct falcon_rtl_dma_pool pool={0};struct falcon_rtl_dma_ops ops={&m,allocate,release};
 assert(falcon_rtl_dma_allocate(&pool,&ops));
 struct falcon_rtl_packets p={0};assert(falcon_rtl_packets_attach(&p,&pool,&m,live,kick));
 falcon_u8 mpdu[64]={0xb0};mpdu[4]=2;mpdu[22]=0x20;
 assert(!falcon_rtl_packets_tx(&p,mpdu,sizeof mpdu));
 m.live=1;assert(falcon_rtl_packets_tx(&p,mpdu,sizeof mpdu)&&m.last==2);
 struct falcon_rtl_tx_desc*tx=pool.regions[2].cpu;
 assert(tx[0].w[0]&0x80000000u);assert(tx[0].w[10]==pool.regions[10].bus);
 assert(!memcmp(pool.regions[10].cpu,mpdu,sizeof mpdu));
 struct falcon_rtl_rx_desc*rx=pool.regions[7].cpu;
 falcon_u8*outbuf=pool.regions[15].cpu;memcpy(outbuf+8,mpdu,sizeof mpdu);
 rx[0].w[0]=0x30010000u|68;rx[0].w[2]=0;
 falcon_u8 out[128];falcon_size n=0;falcon_i16 rssi=0;
 assert(falcon_rtl_packets_rx(&p,out,sizeof out,&n,&rssi)==1&&n==64&&!memcmp(out,mpdu,64));
 assert(rx[0].w[0]&0x80000000u);
 rx[1].w[0]=0x30004040u;assert(falcon_rtl_packets_rx(&p,out,sizeof out,&n,&rssi)==1&&n==0);
 assert(falcon_rtl_packets_rx(&p,out,sizeof out,&n,&rssi)==0);
 assert(p.rx_completed==2&&p.rx_good==1&&p.rx_dropped==1&&p.rx_crc==1&&!p.rx_reports);
 rx[2].w[0]=0x30000040u;rx[2].w[2]=1u<<28;
 assert(falcon_rtl_packets_rx(&p,out,sizeof out,&n,&rssi)==1&&n==0);
 assert(p.rx_completed==3&&p.rx_good==1&&p.rx_dropped==2&&p.rx_reports==1);
 for(unsigned j=3;j<FALCON_RTL_RX_COUNT;j++){
  rx[j].w[0]=0x30000044u;rx[j].w[2]=0;
  memcpy(outbuf+j*FALCON_RTL_DMA_BUFSIZE,mpdu,sizeof mpdu);
  assert(falcon_rtl_packets_rx(&p,out,sizeof out,&n,&rssi)==1&&n==64&&!memcmp(out,mpdu,64));
 }
 assert(p.rx==0&&rx[FALCON_RTL_RX_COUNT-1].w[0]==0xc0000800u&&rx[0].w[0]==0x80000800u);
 assert(p.rx_completed==FALCON_RTL_RX_COUNT);
 m.live=0;assert(falcon_rtl_dma_release(&pool,&ops,1));assert(m.freed==16);
 puts("PASS: descriptor-backed TX data copy/ownership/kick and RX copy/rearm/CRC rejection (DMA memory model)");
 return 0;
}
