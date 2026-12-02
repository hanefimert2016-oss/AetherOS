/*
 * Adapted from FreeBSD sys/dev/rtwn/rtl8723b/r23b_calib.c
 * at 551b7c5e12bfea623a47edf97ad5689732a1233f.
 * Copyright (c) 2026 Ahmad Khalifa <vexeduxr@FreeBSD.org>
 * Copyright (c) 2026 FalconOS contributors (adaptation).
 * SPDX-License-Identifier: BSD-2-Clause
 * See licenses/rtl8723b-calibration-BSD-2-Clause.txt.
 *
 * Restricted single-antenna experimental RTL8723B PHY bring-up. The USB reference
 * is not evidence of PCIe hardware acceptance. This code has no Linux
 * dependency and must not be called until board prerequisites are proven.
 */
#include "rtl8723be_rfcal.h"
typedef falcon_u32 U;typedef falcon_u8 B;
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
static int gate(struct falcon_rtl_cal_io *i){
 return i&&i->exclusive&&i->powered&&i->bb_initialized&&i->firmware_running&&i->dma_stopped&&(i->antenna==RTL_ANT_S0||i->antenna==RTL_ANT_S1)&&i->read8&&i->write8&&i->read32&&i->write32&&i->rf_read&&i->rf_write&&i->delay_us&&i->firmware_calibration;
}
static int r8(struct falcon_rtl_cal_io*i,U a,B*v){return i->read8(i->ctx,a,v);}
static int w8(struct falcon_rtl_cal_io*i,U a,B v){return i->write8(i->ctx,a,v);}
static int r32(struct falcon_rtl_cal_io*i,U a,U*v){return i->read32(i->ctx,a,v)&&*v!=0xffffffffu;}
static int w32(struct falcon_rtl_cal_io*i,U a,U v){return i->write32(i->ctx,a,v);}
static int rr(struct falcon_rtl_cal_io*i,U a,U*v){return i->rf_read(i->ctx,0,a,v)&&*v<=0xfffffu;}
static int rw(struct falcon_rtl_cal_io*i,U a,U v){return v<=0xfffffu&&i->rf_write(i->ctx,0,a,v);}
static int bb_mask(struct falcon_rtl_cal_io*i,U a,U mask,U v){U old;return r32(i,a,&old)&&w32(i,a,(old&~mask)|(v&mask));}
static int rf_mask(struct falcon_rtl_cal_io*i,U a,U mask,U v){U old;return rr(i,a,&old)&&rw(i,a,(old&~mask)|(v&mask));}
static int signed10(unsigned x){return (x&512)?(int)x-1024:(int)x;}
static unsigned delta(int a,int b){int d=a-b;return (unsigned)(d<0?-d:d);}
static unsigned field(U v){return (v>>16)&1023u;}
static int good(unsigned a,unsigned b,unsigned invalid_a,unsigned invalid_b){
 return a>0xf0&&a<0x110&&a!=invalid_a&&b!=invalid_b&&delta(signed10(b),0)<15;
}
int falcon_rtl_lc_calibrate(struct falcon_rtl_cal_io*i){
 if(!gate(i))return RTL_CAL_UNAVAILABLE;
 B mode,pause;U channel,ldo;
 if(!r8(i,0xd03,&mode)||!r8(i,0x522,&pause)||!rr(i,0x18,&channel)||!rr(i,0xb0,&ldo))return RTL_CAL_IO_ERROR;
 /* Continuous test transmission is deliberately unsupported. */
 if(mode&0x70u)return RTL_CAL_UNAVAILABLE;
 int ok=w8(i,0x522,0xff)&&rw(i,0xb0,0xdfbe0)&&rw(i,0x18,channel|0x8000u);
 if(ok)i->delay_us(i->ctx,100000);
 int restored=rw(i,0xb0,0xdffe0);
 restored=rw(i,0x18,channel&~0x8000u)&&restored;
 restored=w8(i,0x522,pause)&&restored;
 if(!restored){i->powered=0;return RTL_CAL_RESTORE_FAILED;}
 (void)ldo; /* reference requires prescribed LDO OFF state, not old value */
 return ok?RTL_CAL_OK:RTL_CAL_IO_ERROR;
}
static const U adda[]={0x85c,0xe6c,0xe70,0xe74,0xe78,0xe7c,0xe80,0xe84,0xe88,0xe8c,0xed0,0xed4,0xed8,0xedc,0xee0,0xeec};
static const U bb[]={0xc04,0xc08,0x874,0xb68,0xb6c,0x870,0x860,0x864,0xa04,0xe28,0xe30,0xe34,0xe38,0xe3c,0xe40,0xe44,0xe4c,0xe50,0xe54,0xe58,0xe5c,0x948,0x764,0x40};
static const U rf[]={0xef,0x30,0x31,0x32,0xed,0x43,0xdf,0x55};
static const U mac[]={0x522,0x550,0x551};
struct saved{U adda[COUNT(adda)],bb[COUNT(bb)],rf[COUNT(rf)];B mac[COUNT(mac)];};
static int snapshot(struct falcon_rtl_cal_io*i,struct saved*s){
 for(unsigned k=0;k<COUNT(adda);k++)if(!r32(i,adda[k],&s->adda[k]))return 0;
 for(unsigned k=0;k<COUNT(bb);k++)if(!r32(i,bb[k],&s->bb[k]))return 0;
 for(unsigned k=0;k<COUNT(rf);k++)if(!rr(i,rf[k],&s->rf[k]))return 0;
 for(unsigned k=0;k<COUNT(mac);k++)if(!r8(i,mac[k],&s->mac[k]))return 0;
 return 1;
}
static int restore(struct falcon_rtl_cal_io*i,const struct saved*s){
 int ok=w32(i,0xe28,s->bb[9]&0xffu);
 for(unsigned k=0;k<COUNT(rf);k++)ok=rw(i,rf[k],s->rf[k])&&ok;
 for(unsigned k=0;k<COUNT(adda);k++)ok=w32(i,adda[k],s->adda[k])&&ok;
 for(unsigned k=0;k<COUNT(bb);k++)ok=w32(i,bb[k],s->bb[k])&&ok;
 for(unsigned k=0;k<COUNT(mac);k++)ok=w8(i,mac[k],s->mac[k])&&ok;
 return ok;
}
struct step{U a,v;};
static int batch(struct falcon_rtl_cal_io*i,const struct step*s,unsigned n){for(unsigned k=0;k<n;k++)if(!w32(i,s[k].a,s[k].v))return 0;return 1;}
static int measure(struct falcon_rtl_cal_io*i,unsigned stage,unsigned *a,unsigned*b){
 static const U gain[]={0xc7f87,0xf7fb7,0xf7d77};
 static const U txpi[]={0x821403ea,0x82160ff0,0x82110000};
 static const U rxpi[]={0x28110000,0x28110000,0x2816001f};
 static const U agc[]={0x00462911,0x0046a911,0x0046a8d1};
 if(stage>2)return -1;
 U antenna,grant,flags,x,y,verify;
 const int s0=i->antenna==RTL_ANT_S0;
 const U route=rtl_antenna_route(i->antenna);
 if(!r32(i,0x948,&antenna)||!r32(i,0x764,&grant)||!bb_mask(i,0xe28,~0xffu,0)||
    !w32(i,0x948,route)||!r32(i,0x948,&verify)||verify!=route||
    !rf_mask(i,0xef,0x80000,0x80000)||!rw(i,0x30,stage?0x30000:0x20000)||
    !rw(i,0x31,stage?0x1f:0x3f)||!rw(i,0x32,gain[stage]))return -1;
 if(s0&&stage==0&&!rf_mask(i,0xed,0x20,0))return -1;
 if(stage<2){if(!w32(i,0xe40,0x01007c00))return -1;}
 else if(!rw(i,0xdf,0xf80)||!rw(i,0x55,0x4021f))return -1;
 const struct step writes[]={{0xe44,0x01004800},{0xe30,stage==2?0x38008c1c:0x18008c1c},{0xe34,stage==2?0x18008c1c:0x38008c1c},{0xe50,0x38008c1c},{0xe54,0x38008c1c},{0xe38,txpi[stage]},{0xe3c,s0&&stage==0?0x28160000:rxpi[stage]},{0xe58,0x82110000},{0xe5c,0x28110000},{0xe4c,agc[stage]}};
 if(!batch(i,writes,COUNT(writes))||!bb_mask(i,0xe28,~0xffu,0x80800000)||
    !w32(i,0x948,route)||!w32(i,0x764,0x800)||!w32(i,0xe48,0xf9000000)||!w32(i,0xe48,0xf8000000))return -1;
 i->delay_us(i->ctx,20000);
 if(!w32(i,0x948,antenna)||!w32(i,0x764,grant)||!bb_mask(i,0xe28,~0xffu,0)||!r32(i,0xeac,&flags))return -1;
 if(stage==2){if(!r32(i,0xea4,&x)||!rw(i,0xdf,0x780))return -1;y=flags;if(flags&(1u<<27))return 0;}
 else{if(flags&(1u<<28))return 0;if(!r32(i,0xe94,&x)||!r32(i,0xe9c,&y))return -1;}
 *a=field(x);*b=field(y);return good(*a,*b,stage==2?0x132:0x142,stage==2?0x36:0x42);
}
static int run(struct falcon_rtl_cal_io*i,const struct saved*s,struct falcon_rtl_iq_result*v){
 for(unsigned k=0;k<COUNT(adda);k++)if(!w32(i,adda[k],0x01c00014))return -1;
 if(!w8(i,0x522,0x3f)||!w8(i,0x550,s->mac[1]&~8u)||!w8(i,0x551,s->mac[2]&~8u)||
    !bb_mask(i,0x40,0x20,0)||!bb_mask(i,0xa04,0x0f000000,0x0f000000)||
    !w32(i,0xc04,0x03a05600)||!w32(i,0xc08,0x000800e4)||!w32(i,0x874,0x22204000)||
    !bb_mask(i,0xe28,~0xffu,0)||!rf_mask(i,0xef,0x80000,0x80000)||
    !rw(i,0x30,0x30000)||!rw(i,0x31,0x1f)||!rw(i,0x32,0xf7fb7)||
    !rf_mask(i,0xed,0x20,i->antenna==RTL_ANT_S0?0:0x20)||!rw(i,0x43,0x60fbd))return -1;
 unsigned a=0,b=0;int tx=0,rx=0;
 for(unsigned k=0;k<2&&!tx;k++){tx=measure(i,0,&a,&b);if(tx<0)return -1;}
 if(!tx)return 0;
 v->tx_i=(falcon_u16)a;v->tx_q=(falcon_u16)b;
 for(unsigned k=0;k<2&&!rx;k++){
  int t=measure(i,1,&a,&b);if(t<0)return -1;if(!t)continue;
  if(!w32(i,0xe40,0x80007c00u|(a<<16)|b))return -1;
  rx=measure(i,2,&a,&b);if(rx<0)return -1;
 }
 if(!rx)return 0;
 v->rx_i=(falcon_u16)a;v->rx_q=(falcon_u16)b;return 1;
}
static int agree(const struct falcon_rtl_iq_result*a,const struct falcon_rtl_iq_result*b){
 return delta(a->tx_i,b->tx_i)<=5&&delta(signed10(a->tx_q),signed10(b->tx_q))<=5&&delta(a->rx_i,b->rx_i)<=5&&delta(signed10(a->rx_q),signed10(b->rx_q))<=5;
}
/* Arithmetic floor for signed Q8 and Q7 products; no signed-shift dependency. */
static int scale(int x,unsigned n){int d=1<<(int)n;return x>=0?x/d:-((-x+d-1)/d);}
static int apply(struct falcon_rtl_cal_io*i,const struct falcon_rtl_iq_result*v){
 const U regs[]={0xc80,0xc4c,0xc94,0xc14,0xca0};U old[COUNT(regs)],next[COUNT(regs)];
 for(unsigned k=0;k<COUNT(regs);k++)if(!r32(i,regs[k],&old[k]))return RTL_CAL_IO_ERROR;
 unsigned gain=(old[0]>>22)&1023;if(!gain)return RTL_CAL_UNAVAILABLE;
 int x=signed10(v->tx_i)*(int)gain,y=signed10(v->tx_q)*(int)gain;
 U a=(U)scale(x,8)&1023u,c=(U)scale(y,8)&1023u;
 next[0]=(old[0]&~0x003f03ffu)|a|((c&63u)<<16);
 next[1]=(old[1]&~0xa0000000u)|(((U)scale(x,7)&1u)<<31)|(((U)scale(y,7)&1u)<<29);
 next[2]=(old[2]&0x0fffffffu)|((c>>6)<<28);
 next[3]=(old[3]&0xffff0000u)|v->rx_i|((v->rx_q&63u)<<10);
 next[4]=(old[4]&0x0fffffffu)|((U)(v->rx_q>>6)<<28);
 for(unsigned k=0;k<COUNT(regs);k++)if(!w32(i,regs[k],next[k])){
  int ok=1;for(unsigned j=0;j<COUNT(regs);j++)ok=w32(i,regs[j],old[j])&&ok;
  if(!ok){i->powered=0;return RTL_CAL_RESTORE_FAILED;}return RTL_CAL_IO_ERROR;
 }
 return RTL_CAL_OK;
}
static int calibrate_selected(struct falcon_rtl_cal_io*i,struct falcon_rtl_iq_result*out){
 if(!gate(i)||!out)return RTL_CAL_UNAVAILABLE;
 struct saved s;struct falcon_rtl_iq_result runs[3];unsigned valid=0;
 if(!snapshot(i,&s)||(s.bb[9]&~0xffu))return RTL_CAL_UNAVAILABLE;
 if(!i->firmware_calibration(i->ctx,1))return RTL_CAL_IO_ERROR;
 int result=RTL_CAL_UNSTABLE;struct falcon_rtl_iq_result chosen={0};
 for(unsigned k=0;k<3;k++){
  int r=run(i,&s,&runs[k]);
  if(!restore(i,&s)){i->powered=0;result=RTL_CAL_RESTORE_FAILED;break;}
  if(r<0){result=RTL_CAL_IO_ERROR;break;}
  if(r==0)continue;
  for(unsigned j=0;j<k;j++)if((valid&(1u<<j))&&agree(&runs[j],&runs[k])){chosen=runs[j];result=RTL_CAL_OK;break;}
  if(result==RTL_CAL_OK)break;
  valid|=1u<<k;
 }
 if(!i->firmware_calibration(i->ctx,0)){i->powered=0;return RTL_CAL_RESTORE_FAILED;}
 if(result==RTL_CAL_OK){result=apply(i,&chosen);if(result==RTL_CAL_OK)*out=chosen;}
 return result;
}

int falcon_rtl_iq_calibrate_s1(struct falcon_rtl_cal_io*i,struct falcon_rtl_iq_result*out){
 return i&&i->antenna==RTL_ANT_S1?calibrate_selected(i,out):RTL_CAL_UNAVAILABLE;
}
int falcon_rtl_iq_calibrate_s0(struct falcon_rtl_cal_io*i,struct falcon_rtl_iq_result*out){
 return i&&i->antenna==RTL_ANT_S0?calibrate_selected(i,out):RTL_CAL_UNAVAILABLE;
}
