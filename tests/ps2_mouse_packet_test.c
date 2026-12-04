#include <assert.h>
#include <stdio.h>
#include "../kernel/falcon.h"
fb_t FB={.width=1000,.height=800};
static u32 now;
u32 pit_ms(void){return now;}
void ps2_init(void){}
void ps2_poll(void){}
static void pos(i32 x,i32 y,bool l){
 i32 a,b;bool c;mouse_get(&a,&b,&c);assert(a==x&&b==y&&c==l);
}
static void packet(u8 a,u8 b,u8 c){
 mouse_receive_byte(a);mouse_receive_byte(b);mouse_receive_byte(c);
}
int main(void){
 mouse_set_protocol(0);pos(500,400,false);
 packet(0x08,5,4);pos(505,396,false);
 packet(0x38,251,252);pos(500,400,false);
 packet(0x08,200,0);pos(540,400,false);
 packet(0xc8,255,255);pos(540,400,false);
 mouse_receive_byte(0xfa);packet(0x08,2,0);pos(542,400,false);
 mouse_receive_byte(0x08);now+=100;packet(0x08,3,0);pos(545,400,false);
 mouse_receive_byte(0x08);mouse_reset_packet();packet(0x09,0,0);
 pos(545,400,true);assert(mouse_consume_click());assert(!mouse_consume_double());
 packet(0x08,0,0);now+=100;packet(0x09,1,0);assert(mouse_consume_click());assert(mouse_consume_double());
 packet(0x08,30,0);now+=100;packet(0x09,0,0);assert(mouse_consume_click());assert(!mouse_consume_double());
 mouse_set_protocol(3);pos(500,400,false);
 packet(0x08,7,2);pos(500,400,false);
 mouse_receive_byte(0xff);pos(507,398,false);assert(mouse_consume_wheel()==-1);
 packet(0x08,1,1);mouse_receive_byte(2);pos(508,397,false);assert(mouse_consume_wheel()==2);
 mouse_set_protocol(4);packet(0x0c,0,0);mouse_receive_byte(0x3f);
 assert(mouse_button_mask()==28&&mouse_consume_wheel()==-1);
 for(int i=0;i<10;i++){packet(0x08,0,0);mouse_receive_byte(7);}
 assert(mouse_consume_wheel()==32);assert(mouse_consume_wheel()==0);
 packet(0x08,0,0);mouse_receive_byte(0xf0);assert(mouse_consume_wheel()==0);
 packet(0x08,0,0);mouse_receive_byte(1);mouse_drain();assert(mouse_consume_wheel()==0);
 mouse_set_protocol(255);packet(0x09,10,10);pos(500,400,false);
 puts("PASS: PS/2 relative motion, packet length, timeout, overflow, resync, signed wheel and Explorer buttons");
 return 0;
}
