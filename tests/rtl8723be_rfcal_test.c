#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "rtl8723be_rfcal.h"
struct model { falcon_u32 regs[4096],rf[256]; falcon_u8 byte[4096]; unsigned writes,shot,begin,end,delays,bad,unstable; };
static int read8(void*p,falcon_u32 a,falcon_u8*v){struct model*m=p;if(a>=4096)return 0;*v=m->byte[a];return 1;}
static int write8(void*p,falcon_u32 a,falcon_u8 v){struct model*m=p;if(a>=4096)return 0;m->byte[a]=v;m->writes++;return 1;}
static int read32(void*p,falcon_u32 a,falcon_u32*v){
 struct model*m=p;if(a>=4096)return 0;
 unsigned k=(m->unstable&&m->shot>3)?0x10:0;
 if(a==0xeac){*v=m->bad?0x18000000u:(2u+k)<<16;return 1;}
 if(a==0xe94||a==0xea4){*v=(0x100u+k)<<16;return 1;}
 if(a==0xe9c){*v=2u<<16;return 1;}
 *v=m->regs[a];return 1;
}
static int write32(void*p,falcon_u32 a,falcon_u32 v){struct model*m=p;if(a>=4096)return 0;m->regs[a]=v;m->writes++;if(a==0xe48&&v==0xf8000000)m->shot++;return 1;}
static int rfread(void*p,unsigned path,unsigned a,falcon_u32*v){struct model*m=p;if(path||a>=256)return 0;*v=m->rf[a];return 1;}
static int rfwrite(void*p,unsigned path,unsigned a,falcon_u32 v){struct model*m=p;if(path||a>=256)return 0;m->rf[a]=v;m->writes++;return 1;}
static void delay(void*p,falcon_u32 us){struct model*m=p;assert(us==100000||us==20000);m->delays++;}
static int fw(void*p,int v){struct model*m=p;if(v)m->begin++;else m->end++;return 1;}
static struct falcon_rtl_cal_io io(struct model*m){struct falcon_rtl_cal_io x={m,read8,write8,read32,write32,rfread,rfwrite,delay,fw,1,1,1,1,1,1};return x;}
int main(void){
 struct model m={0};struct falcon_rtl_cal_io i=io(&m);struct falcon_rtl_iq_result r;
 m.regs[0xc80]=0x40000000;m.byte[0x522]=0x12;m.rf[0x18]=6;
 i.antenna_s1=0;assert(!falcon_rtl_lc_calibrate(&i));assert(!m.writes);i.antenna_s1=1;
 assert(falcon_rtl_lc_calibrate(&i)==RTL_CAL_OK);assert(m.rf[0x18]==6&&m.byte[0x522]==0x12&&m.delays==1);
 assert(falcon_rtl_iq_calibrate_s1(&i,&r)==RTL_CAL_OK);
 assert(r.tx_i==256&&r.tx_q==2&&r.rx_i==256&&r.rx_q==2);
 assert(m.begin==1&&m.end==1&&m.shot==6&&m.byte[0x522]==0x12&&m.regs[0xe28]==0);
 assert((m.regs[0xc80]&1023)==256&&(m.regs[0xc14]&65535)==2304);
 memset(&m,0,sizeof m);i=io(&m);m.bad=1;m.regs[0xc80]=0x40000000;
 assert(falcon_rtl_iq_calibrate_s1(&i,&r)==RTL_CAL_UNSTABLE);assert(m.begin==1&&m.end==1&&m.regs[0xc80]==0x40000000);
 puts("PASS: BSD-derived S1 LC/IQK sequence, repeat agreement, failure rejection, register restoration and matrix arithmetic (register model only)");
 return 0;
}
