#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../drivers/rtl8723be_rxbringup.h"
struct model{falcon_u8 reg[0x400];unsigned writes,delay,clear,set,stuck;};
static int rd(void*p,falcon_u32 a,falcon_u8*v){struct model*m=p;if(a>=sizeof m->reg)return 0;*v=m->reg[a];return 1;}
static int wr(void*p,falcon_u32 a,falcon_u8 v){
 struct model*m=p;if(a>=sizeof m->reg)return 0;
 if(a==3){
  assert(m->reg[0x301]==255&&(m->reg[0x286]&4));
  if(!(v&1))m->clear++;
  if(v&1){m->set++;if(!m->stuck)m->reg[0x353]&=~3u;}
 }
 m->reg[a]=v;m->writes++;return 1;
}
static void delay(void*p,falcon_u32 v){((struct model*)p)->delay+=v;}
int main(void){
 struct model m={0};struct rtl_rx_boot_io io={&m,rd,wr,delay};unsigned reset=99;
 m.reg[3]=5;
 assert(!rtl_rx_cold_prepare(&io,1,0,1,&reset)&&!m.writes);
 assert(!rtl_rx_cold_prepare(&io,1,1,0,&reset)&&!m.writes);
 assert(rtl_rx_cold_prepare(&io,1,1,1,&reset)&&!reset&&!m.clear);
 m.reg[0x353]|=2;assert(rtl_rx_cold_prepare(&io,1,1,1,&reset)&&reset&&m.clear==1&&m.set==1);
 assert((m.reg[3]&5)==5&&!(m.reg[0xcc]&4)&&(m.reg[0xfa]&2));
 memset(&m,0,sizeof m);m.reg[3]=4;
 assert(rtl_rx_cold_prepare(&io,1,1,1,&reset)&&reset&&m.reg[3]==5);
 memset(&m,0,sizeof m);m.reg[3]=5;m.reg[0x353]=2;m.stuck=1;
 assert(!rtl_rx_cold_prepare(&io,1,1,1,&reset));
 assert(!(m.reg[0xcc]&4)&&m.reg[0x301]==255);
 puts("PASS: cold PCIe DMA recovery, healthy no-reset path, disabled function, persistent hang and live-DMA rejection (register model)");
 return 0;
}
