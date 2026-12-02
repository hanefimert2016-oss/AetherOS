/* Original FalconOS platform contract. PCI Bus PM Interface 1.2, 5.4.1:
 * D3hot->D0 requires at least 10 ms before subsequent config access.
 * No proprietary RF sequence, and no automatic enable of bus mastering. */
#include "rtl8723be_platform.h"
typedef falcon_u16 u16;typedef falcon_u32 u32;typedef falcon_u64 u64;typedef falcon_size sz;
int falcon_rtl_pci_enter_d0(const struct falcon_rtl8723be_pci*d,const struct falcon_rtl_pci_pm*p){
 if(!d||!p||!p->read16||!p->write16||!p->wait_us||d->malformed_caps||!d->pm_cap||d->pm_cap<0x40||d->pm_cap>0xf8||(d->pm_cap&3))return 0;
 u16 vendor,device,cap,command,pm;
 if(!p->read16(p->ctx,d->bdf,0,&vendor)||vendor!=0x10ec||
    !p->read16(p->ctx,d->bdf,2,&device)||device!=0xb723||
    !p->read16(p->ctx,d->bdf,d->pm_cap,&cap)||(cap&255u)!=1||
    !p->read16(p->ctx,d->bdf,4,&command)||command==0xffffu)return 0;
 /* Refuse already-owned/bus-mastering device. Do not interrupt live DMA. */
 if(command&4)return 0;
 if(!p->read16(p->ctx,d->bdf,d->pm_cap+4,&pm)||pm==0xffffu)return 0;
 if(!(pm&3))return 1;
 /* PME_Status is W1C: write zero, not the previously read value. */
 if(!p->write16(p->ctx,d->bdf,d->pm_cap+4,(u16)(pm&~0x8003u)))return 0;
 p->wait_us(p->ctx,20000);
 if(!p->read16(p->ctx,d->bdf,d->pm_cap+4,&pm)||pm==0xffffu||(pm&3))return 0;
 if(!p->read16(p->ctx,d->bdf,0,&vendor)||vendor!=0x10ec||
    !p->read16(p->ctx,d->bdf,2,&device)||device!=0xb723||
    !p->read16(p->ctx,d->bdf,4,&command)||(command&4))return 0;
 return 1;
}
static int valid(const struct falcon_rtl_dma_region*r,sz len,unsigned alignment){
 return r->cpu&&r->length==len&&r->bus>=0x100000ull&&r->bus<0x100000000ull&&len<=0x100000000ull-r->bus&&
    !(r->bus&(alignment-1u))&&!((__UINTPTR_TYPE__)r->cpu&(alignment-1u))&&len<=~(__UINTPTR_TYPE__)0-(__UINTPTR_TYPE__)r->cpu;
}
static int overlaps(const struct falcon_rtl_dma_region*a,const struct falcon_rtl_dma_region*b){
 __UINTPTR_TYPE__ x=(__UINTPTR_TYPE__)a->cpu,y=(__UINTPTR_TYPE__)b->cpu;
 return (a->bus<b->bus+b->length&&b->bus<a->bus+a->length)||(x<y+b->length&&y<x+a->length);
}
int falcon_rtl_dma_release(struct falcon_rtl_dma_pool*p,const struct falcon_rtl_dma_ops*o,int stopped){
 if(!p||!o||!o->release||!stopped||p->allocated>16)return 0;
 p->initialized=0;
 while(p->allocated){struct falcon_rtl_dma_region*r=&p->regions[--p->allocated];o->release(o->ctx,r);r->cpu=0;r->bus=0;r->length=0;}
 return 1;
}
int falcon_rtl_dma_allocate(struct falcon_rtl_dma_pool*p,const struct falcon_rtl_dma_ops*o){
 if(!p||!o||!o->allocate||!o->release||p->allocated||p->initialized)return 0;
 for(unsigned j=0;j<16;j++){
  /* [0..6] TX rings, [7] RX ring, [8..14] TX frame memory, [15] RX frames. */
  sz len=(j<7?sizeof(struct falcon_rtl_tx_desc):j==7?sizeof(struct falcon_rtl_rx_desc):FALCON_RTL_DMA_BUFSIZE)*(j==7||j==15?FALCON_RTL_RX_COUNT:FALCON_RTL_DMA_COUNT);
  struct falcon_rtl_dma_region r={0};
  if(!o->allocate(o->ctx,len,256,&r))goto fail;
  p->regions[p->allocated++]=r;
  if(!valid(&r,len,256))goto fail;
  for(unsigned k=0;k<j;k++)if(overlaps(&r,&p->regions[k]))goto fail;
  unsigned char*b=r.cpu;for(sz k=0;k<len;k++)b[k]=0;
 }
 for(unsigned q=0;q<7;q++)if(!falcon_rtl_tx_ring(p->regions[q].cpu,p->regions[q].bus,FALCON_RTL_DMA_COUNT))goto fail;
 if(!falcon_rtl_rx_ring(p->regions[7].cpu,p->regions[7].bus,FALCON_RTL_RX_COUNT,p->regions[15].bus,FALCON_RTL_DMA_BUFSIZE))goto fail;
 p->initialized=1;return 1;
fail:
 (void)falcon_rtl_dma_release(p,o,1);return 0;
}
int falcon_rtl_dma_program(struct falcon_rtl_dma_pool*p,struct falcon_rtl_io*i){
 if(!p||!p->initialized||p->allocated!=16||!i||!i->prepared||!i->dma_stopped)return 0;
 u64 tx[7];for(unsigned j=0;j<7;j++)tx[j]=p->regions[j].bus;
 return falcon_rtl_dma_set_bases(i,tx,p->regions[7].bus);
}
