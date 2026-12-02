#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rtl8723be_platform.h"
struct model{unsigned ticks,wait,write,alloc,release,fail_at,alias;falcon_u16 pm,command;};
static int read16(void *p,falcon_u32 b,falcon_u32 a,falcon_u16*v){
 struct model*m=p;assert(b==0x10200);if(a==0)*v=0x10ec;else if(a==2)*v=0xb723;else if(a==4)*v=m->command;else if(a==0x40)*v=1;else if(a==0x44){if(m->write)assert(m->wait>=10000);*v=m->pm;}else return 0;
 if(m->write)assert(m->wait>=10000);
 return 1;
}
static int write16(void*p,falcon_u32 b,falcon_u32 a,falcon_u16 v){struct model*m=p;assert(b==0x10200&&a==0x44&&!(v&0x8003));m->write++;m->pm=v;return 1;}
static void wait_us(void*p,falcon_u32 v){((struct model*)p)->wait+=v;}
static int alloc(void*p,falcon_size n,unsigned a,struct falcon_rtl_dma_region*r){struct model*m=p;if(m->fail_at&&m->alloc==m->fail_at)return 0;r->cpu=aligned_alloc(a,n);if(!r->cpu)return 0;r->length=n;r->bus=0x200000+(m->alias?0:m->alloc)*0x10000u;m->alloc++;return 1;}
static void release(void*p,struct falcon_rtl_dma_region*r){struct model*m=p;free(r->cpu);m->release++;}
int main(void){
 struct model m={0};m.pm=0x8103;
 struct falcon_rtl8723be_pci d={0};d.bdf=0x10200;d.pm_cap=0x40;
 struct falcon_rtl_pci_pm pm={&m,read16,write16,wait_us};
 assert(falcon_rtl_pci_enter_d0(&d,&pm));assert(m.write==1&&m.wait>=10000&&m.pm==0x100);
 m.command=4;assert(!falcon_rtl_pci_enter_d0(&d,&pm));m.command=0;
 struct falcon_rtl_dma_pool pool={0};struct falcon_rtl_dma_ops ops={&m,alloc,release};
 assert(falcon_rtl_dma_allocate(&pool,&ops));assert(pool.initialized&&pool.allocated==16);
 struct falcon_rtl_rx_desc*rx=pool.regions[7].cpu;assert(rx[0].w[6]==pool.regions[15].bus);
 assert(pool.regions[7].length==FALCON_RTL_RX_COUNT*sizeof(*rx));
 assert(pool.regions[15].length==FALCON_RTL_RX_COUNT*FALCON_RTL_DMA_BUFSIZE);
 assert(rx[FALCON_RTL_RX_COUNT-1].w[0]==0xc0000800u);
 assert(!falcon_rtl_dma_release(&pool,&ops,0));assert(falcon_rtl_dma_release(&pool,&ops,1));assert(m.alloc==m.release);
 m.alloc=m.release=0;m.fail_at=5;assert(!falcon_rtl_dma_allocate(&pool,&ops));assert(m.release==5&&pool.allocated==0);
 m.alloc=m.release=0;m.fail_at=0;m.alias=1;assert(!falcon_rtl_dma_allocate(&pool,&ops));assert(m.release==2);
 puts("PASS: PCI D0 recovery delay, W1C handling, DMA32 mapping contract, cleanup and alias rejection (mock only)");
 return 0;
}
