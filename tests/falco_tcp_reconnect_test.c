#include "falcon.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
volatile u32 g_ticks;
static u8 local[4]={10,0,2,15},remote[4]={192,0,2,1},pending[40];
static bool queued,drop_syn;
static u32 wait_calls;
static bool stop_wait(void){return ++wait_calls<5;}
static u16 ports[8];static u32 count;
void k_memset(void*d,u8 v,u32 n){memset(d,v,n);}
void k_memcpy(void*d,const void*s,u32 n){memcpy(d,s,n);}
u64 rdtsc(void){return 123456789ull;}
bool net_present(void){return true;}
bool native_net_ready(void){return true;}
void native_net_local_ipv4(u8 out[4]){memcpy(out,local,4);}
static u16 be16(const u8*p){return ((u16)p[0]<<8)|p[1];}
static u32 be32(const u8*p){return ((u32)p[0]<<24)|((u32)p[1]<<16)|((u32)p[2]<<8)|p[3];}
static void w16(u8*p,u16 n){p[0]=(u8)(n>>8);p[1]=(u8)n;}
static void w32(u8*p,u32 n){p[0]=(u8)(n>>24);p[1]=(u8)(n>>16);p[2]=(u8)(n>>8);p[3]=(u8)n;}
static u16 checksum(const u8*p){u32 sum=6+20;for(u32 i=12;i<40;i+=2)sum+=be16(p+i);while(sum>>16)sum=(sum&65535)+(sum>>16);return (u16)~sum;}
bool native_net_ipv4_send(const u8 addr[4],u8 proto,const u8*seg,u16 n){
    assert(!memcmp(addr,remote,4)&&proto==6&&n>=20);
    if(seg[13]==2){
        if(drop_syn)return true;
        assert(count<8);
        ports[count++]=be16(seg);
        memset(pending,0,sizeof pending);pending[0]=0x45;
        memcpy(pending+12,remote,4);memcpy(pending+16,local,4);
        w16(pending+20,be16(seg+2));w16(pending+22,be16(seg));
        w32(pending+24,5000);w32(pending+28,be32(seg+4)+1);
        pending[32]=0x50;pending[33]=0x12;w16(pending+34,4096);
        w16(pending+36,checksum(pending));queued=true;
    }
    return true;
}
void native_net_poll(void){g_ticks++;if(queued){queued=false;native_tcp_receive(pending,sizeof pending);}}
int main(void){
    assert(native_tcp_connect(remote,443));native_tcp_close();
    assert(native_tcp_connect(remote,443));native_tcp_close();
    i32 a=native_tcp_socket_open(remote,443),b=native_tcp_socket_open(remote,443);
    assert(a>0&&b>0&&a!=b);
    assert(native_tcp_socket_close(a)&&native_tcp_socket_close(b));
    native_tcp_reset_all();assert(native_tcp_connect(remote,443));native_tcp_close();
    assert(count==5);
    for(u32 i=0;i<count;i++){assert(ports[i]>=49152u);for(u32 j=0;j<i;j++)assert(ports[i]!=ports[j]);}
    puts("PASS Falco HTTPS TCP: fresh source port for each sequential and concurrent connection");
    drop_syn=true;wait_calls=0;native_tcp_set_wait_hook(stop_wait);
    u32 started=g_ticks;assert(!native_tcp_connect(remote,443));
    assert(g_ticks-started<10&&wait_calls>=5);
    native_tcp_set_wait_hook(0);drop_syn=false;
    assert(native_tcp_connect(remote,443));
    native_tcp_set_wait_hook(stop_wait);wait_calls=0;u8 byte;
    started=g_ticks;assert(native_tcp_read(&byte,1,1000)<0&&g_ticks-started<10);
    native_tcp_set_wait_hook(0);native_tcp_close();
    puts("PASS Falco cancellation: silent SYN and read return promptly; next connection works");
    return 0;
}
