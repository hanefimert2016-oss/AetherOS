/* Exercise the real shared controller driver with deterministic port I/O. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/falcon.h"
struct event {u8 byte,status;};
static struct event q[128];
static unsigned head,tail,mode,reads,writes;
static u8 cfg=0x30;
static bool absent;
static unsigned kb,ms,reset_count;
static u8 protocol=255,supported_id,negotiated_id,rate1,rate2;
static bool rate_argument;
static u8 last_k,last_m;
static void enqueue(u8 b,u8 s){assert(tail<128);q[tail++]=(struct event){b,s};}
u8 inb(u16 port){
 if(port==0x64)return absent?0xff:head<tail?(u8)(1|q[head].status):0;
 assert(port==0x60&&head<tail);reads++;return q[head++].byte;
}
void outb(u16 port,u8 v){
 if(port==0xe9)return;
 writes++;
 if(port==0x64){
  switch(v){
   case 0xad:cfg|=0x10;break;
   case 0xa7:cfg|=0x20;break;
   case 0xae:cfg&=~0x10;break;
   case 0xa8:cfg&=~0x20;break;
   case 0x20:enqueue(cfg,0);break;
   case 0x60:mode=1;break;
   case 0xd4:mode=2;break;
   default:assert(0);
  }
 }else{
  assert(port==0x60);
  if(mode==1)cfg=v;
  else{
   enqueue(0xfa,mode==2?0x20:0);
   if(mode==2){
     if(rate_argument){
       if(rate1==200&&rate2==100&&v==80&&supported_id>=3)negotiated_id=3;
       if(rate1==200&&rate2==200&&v==80&&supported_id==4&&negotiated_id==3)negotiated_id=4;
       rate1=rate2;rate2=v;rate_argument=false;
     }else if(v==0xf3)rate_argument=true;
     else if(v==0xff){negotiated_id=rate1=rate2=0;enqueue(0xaa,0x20);enqueue(0,0x20);}
     else if(v==0xf6){negotiated_id=rate1=rate2=0;}
     else if(v==0xf2)enqueue(negotiated_id,0x20);
   }
  }
  mode=0;
 }
}
void kbd_receive_byte(u8 b){kb++;last_k=b;}
void mouse_receive_byte(u8 b){ms++;last_m=b;}
void mouse_set_protocol(u8 id){protocol=id;}
void mouse_reset_packet(void){reset_count++;}
int main(void){
 absent=true;ps2_init();assert(!strcmp(ps2_status(),"controller absent"));assert(!writes);
 absent=false;ps2_init();assert(!strcmp(ps2_status(),"keyboard + aux ACK"));
 assert((cfg&0x73)==0x43);
 assert(protocol==0&&ps2_aux_id()==0);
 assert(head==tail);
 enqueue(0x1c,0);enqueue(0x08,0x20);enqueue(0x55,0xa0);enqueue(0x2a,0);
 ps2_poll();
 assert(kb==2&&ms==1&&last_k==0x2a&&last_m==0x08);
 u32 k,m,e;ps2_counts(&k,&m,&e);
 assert(k==2&&m==1&&e==1&&reset_count==1);
 unsigned r=reads;ps2_poll();assert(reads==r);
 absent=true;ps2_poll();assert(reads==r);
 for(u8 id=3;id<=4;id++){
  head=tail=0;absent=false;supported_id=id;rate_argument=false;
  ps2_init();assert(!strcmp(ps2_status(),"keyboard + aux ACK"));assert(protocol==id&&ps2_aux_id()==id&&head==tail);
 }
 puts("PASS: i8042 initialization, explicit clocks/translation, shared polling, parity rejection, basic/wheel/Explorer negotiation");
 return 0;
}
