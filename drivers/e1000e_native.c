/* QEMU 82574L BAR2 indirect I/O, legacy descriptors, one polling queue. */
#include "qemu_pci_io.h"
#define N 32u
typedef struct __attribute__((packed)){u64 addr;u16 len,csum;u8 status,errors;u16 special;} rxdesc;
typedef struct __attribute__((packed)){u64 addr;u16 len;u8 cso,cmd,status,css;u16 special;} txdesc;
static volatile rxdesc rx[N] __attribute__((aligned(128)));
static volatile txdesc tx[N] __attribute__((aligned(128)));
static u8 rb[N][2048] __attribute__((aligned(128))),tb[N][2048] __attribute__((aligned(128)));
static u16 port;static volatile u32*mmio;static bool ready,poisoned,legacy82540;
static u32 ri,ti,tc,rc,tbc,rbc,te,re;static u8 mac[6];
static u32 reg(u32 a){if(mmio)return mmio[a/4u];qp_out(port,a);return qp_in(port+4u);}
static void put(u32 a,u32 v){if(mmio){mmio[a/4u]=v;qp_barrier();return;}qp_out(port,a);qp_out(port+4u,v);}
/* Only qp_find-admitted TCG emulations. Legacy BAR0 is 128 KiB,
 * already inside the loader's supervisor-only 4 GiB identity mapping.
 * Unlike the e1000e I/O window, legacy QEMU I/O registers are stubs. */
static bool legacy_mmio(u32 a){
 u32 raw=qp_cfg(a,0x10);
 if(!raw||raw==0xffffffffu||(raw&1u)||((raw&6u)!=0u&&(raw&6u)!=4u))return false;
 if((raw&6u)==4u&&qp_cfg(a,0x14))return false;
 u32 base=raw&~15u;
 if(base<0x80000000u||base>0xfffe0000u||(base&0x1ffffu))return false;
 mmio=(volatile u32*)(uintptr_t)base;return true;
}
static bool mac_load(void){
 u32 lo=reg(0x5400),hi=reg(0x5404);
 if(!(hi&0x80000000u)||(!lo&&!(hi&65535u))){
  for(u32 i=0;i<3;i++){u32 done=legacy82540?0x10u:2u;put(0x14,(i<<(legacy82540?8:2))|1u);u32 t=pit_ms(),v;
   do{v=reg(0x14);if(v&done)break;}while(pit_ms()-t<100u);
   if(!(v&done))return false;mac[2*i]=(u8)(v>>16);mac[2*i+1]=(u8)(v>>24);}
 }else{for(u32 i=0;i<4;i++)mac[i]=(u8)(lo>>(i*8));mac[4]=(u8)hi;mac[5]=(u8)(hi>>8);}
 return !(mac[0]&1u)&&(mac[0]||mac[1]||mac[2]||mac[3]||mac[4]||mac[5]);
}
bool e1000e_init(void){
 if(ready)return true;if(poisoned)return false;
 u32 a,bar=0x18;legacy82540=false;const char*model="82574L";
 if(!qp_find(0x10d38086u,0x020000u,&a)){
   /* QEMU legacy 8254x emulations share the indirect I/O interface.
    * Physical DMA remains denied by qp_find. */
   if(qp_find(0x100e8086u,0x020000u,&a))model="82540EM";
   else if(qp_find(0x100c8086u,0x020000u,&a))model="82544GC";
   else if(qp_find(0x100f8086u,0x020000u,&a))model="82545EM";
   else return false;
   legacy82540=true;bar=0x14;
 }
 qp_log("\nE1000:MODEL ");qp_log(model);qp_log("\n");
 mmio=NULL;port=0;
 qp_log(legacy82540?"\nE1000-82540:BDF ":"\nE1000E:BDF ");qp_hex(a);qp_log(legacy82540?" MMIO BAR0 ":" IO BAR ");qp_hex(qp_cfg(a,legacy82540?0x10:bar));qp_log("\n");
 if(legacy82540?!legacy_mmio(a):!qp_iobar(a,bar,32,&port)){qp_log("E1000E:register BAR rejected\n");return false;}
 if(!qp_dma32((const void*)rx,sizeof rx,128)||!qp_dma32((const void*)tx,sizeof tx,128)||
 !qp_dma32(rb,sizeof rb,128)||!qp_dma32(tb,sizeof tb,128)){qp_log("E1000E:DMA range refused\n");return false;}
 u16 old=(u16)qp_cfg(a,4),decode=legacy82540?2u:1u;qp_cmd(a,(old|decode)&~4u);
 put(0xd8,0xffffffffu);put(0x100,0);put(0x400,0);put(0,reg(0)|(1u<<26));pit_sleep(20);
 u32 t=pit_ms();while((reg(0)&(1u<<26))&&pit_ms()-t<200u)pit_sleep(10);
 if((reg(0)&(1u<<26))||reg(8)==0xffffffffu||!mac_load()){qp_log("E1000E:reset or MAC failed\n");qp_cmd(a,old&~4u);port=0;mmio=NULL;poisoned=true;return false;}
 put(0xd8,0xffffffffu);(void)reg(0xc0);put(0,reg(0)|(1u<<6));
 put(0x5400,(u32)mac[0]|((u32)mac[1]<<8)|((u32)mac[2]<<16)|((u32)mac[3]<<24));
 put(0x5404,0x80000000u|mac[4]|((u32)mac[5]<<8));
 k_memset((void*)rx,0,sizeof rx);k_memset((void*)tx,0,sizeof tx);
 for(u32 i=0;i<N;i++){rx[i].addr=(u64)(uintptr_t)rb[i];tx[i].addr=(u64)(uintptr_t)tb[i];tx[i].status=1;}
 ri=ti=0;
 put(0x2800,(u32)(uintptr_t)rx);put(0x2804,0);put(0x2808,sizeof rx);put(0x2810,0);put(0x2818,N-1u);if(!legacy82540)put(0x2828,reg(0x2828)|(1u<<25));
 put(0x3800,(u32)(uintptr_t)tx);put(0x3804,0);put(0x3808,sizeof tx);put(0x3810,0);put(0x3818,0);if(!legacy82540)put(0x3828,reg(0x3828)|(1u<<25));
 put(0x5000,0);put(0x5008,0);qp_barrier();qp_cmd(a,old|decode|4u|0x400u);
 put(0x410,0x0060200au);put(0x400,2u|8u|(0x10u<<4)|(0x40u<<12));put(0x100,2u|(1u<<15)|(1u<<26));put(0x2818,N-1u);
 /* Wait for actual emulated link status; do not fabricate link up. */
 if(legacy82540){u32 start=pit_ms();while(!(reg(8)&2u)&&pit_ms()-start<3000u)pit_sleep(20);}
 ready=true;qp_log(legacy82540?"E1000-82540:READY STATUS ":"E1000E:READY STATUS ");qp_hex(reg(8));qp_log("\n");return true;
}
bool e1000e_ready(void){return ready;}
bool e1000e_link_up(void){return ready&&(reg(8)&2u)!=0;}
const u8*e1000e_mac(void){return mac;}
bool e1000e_send(const u8*p,u32 n){
 if(!e1000e_link_up()||!p||n<14||n>1514)return false;
 u32 slot=ti;qp_barrier();if(!(tx[slot].status&1u)){te++;return false;}
 k_memcpy(tb[slot],p,n);if(n<60u){k_memset(tb[slot]+n,0,60u-n);n=60u;}
 tx[slot].len=(u16)n;tx[slot].cmd=0x0bu;tx[slot].status=0;tx[slot].cso=tx[slot].css=0;tx[slot].special=0;
 qp_barrier();ti=(ti+1u)%N;put(0x3818,ti);tc++;tbc+=n;return true;
}
void e1000e_poll(void(*consume)(const u8*,u32)){
 if(!ready)return;
 for(u32 i=0;i<16;i++){
  u32 slot=ri;qp_barrier();u8 s=rx[slot].status;if(!(s&1u))break;u16 n=rx[slot].len;
  if((s&2u)&&!rx[slot].errors&&n>=14u&&n<=1514u){rc++;rbc+=n;if(consume)consume(rb[slot],n);}else re++;
  rx[slot].status=0;rx[slot].errors=0;rx[slot].len=0;qp_barrier();ri=(ri+1u)%N;put(0x2818,slot);
 }
}
void e1000e_stats(u32*a,u32*b,u32*c,u32*d,u32*e,u32*f){if(a)*a=tc;if(b)*b=rc;if(c)*c=tbc;if(d)*d=rbc;if(e)*e=te;if(f)*f=re;}
