/* Ethernet/ARP/IPv4/ICMP stack (QEMU rtl8139 + user-net static address).
 * Unlike the previous placeholder, an echo reply must be received to pass.
 * TCP, DHCP and TLS are intentionally NOT implemented by this module.
 */
#include "falcon.h"
static native_wait_hook_t wait_hook;
void native_net_set_wait_hook(native_wait_hook_t hook){wait_hook=hook;}
static bool wait_ok(void){return !wait_hook||wait_hook();}
#include "wifi_station.h"
extern bool rtl8139_init(void);
extern bool rtl8139_ready(void);
extern const u8 *rtl8139_mac(void);
extern bool rtl8139_send(const u8 *,u32);
extern void rtl8139_poll(void (*)(const u8 *,u32));
extern bool e1000e_init(void),e1000e_ready(void),e1000e_link_up(void);
extern const u8*e1000e_mac(void);
extern bool e1000e_send(const u8*,u32);
extern void e1000e_poll(void(*)(const u8*,u32));
extern void e1000e_stats(u32*,u32*,u32*,u32*,u32*,u32*);
extern void native_tcp_receive(const u8 *ip,u32 total);
extern void native_tcp_reset_all(void);
extern void native_dhcp_receive(const u8 *payload,u32 length);

static u8 guest_ip[4]={10,0,2,15};
static u8 guest_mask[4]={255,255,255,0};
static u8 gateway_ip[4]={10,0,2,2};
static u8 peer_mac[6];
static u8 peer_ip[4];
static bool peer_known,echo_seen;
static u16 echo_sequence;
static u32 packets_seen;
/* One bounded DNS-over-UDP request at a time; no background socket API. */
static bool dns_waiting,dns_received;
static u16 dns_id;
static u8 dns_reply[512];
static u32 dns_reply_length;
static u8 dns_ip[4]={10,0,2,3};
static struct falcon_wifi_station *wifi;
static bool wifi_was_up;
static u32 wifi_tx,wifi_rx,wifi_tx_bytes,wifi_rx_bytes,wifi_tx_errors;
extern void net_backend_changed(void);
bool native_net_is_wifi(void){return wifi!=0;}
bool native_net_wired_link(void){return rtl8139_ready()?rtl8139_link_up():e1000e_link_up();}
bool native_net_ready(void){
    return wifi ? wifi->state==FWS_UP && wifi->radio.ready(wifi->radio.ctx) : native_net_wired_link();
}
const u8 *native_net_mac(void){return wifi ? wifi->radio.mac : rtl8139_ready()?rtl8139_mac():e1000e_mac();}
void native_net_clear_route(void){
    k_memset(guest_ip,0,4);k_memset(guest_mask,0,4);k_memset(gateway_ip,0,4);
    k_memset(dns_ip,0,4);peer_known=false;dns_waiting=false;dns_received=false;echo_seen=false;
    native_tcp_reset_all();
}
/* Explicit attachment of an authenticated, caller-owned station only.
 * Do not silently switch a live Ethernet interface or existing sockets.
 * The station and radio provider must remain alive until shutdown. */
bool native_net_bind_wifi(struct falcon_wifi_station *s){
    if(!s||!s->initialized||s->state!=FWS_UP||!s->radio.ready(s->radio.ctx))return false;
    if(wifi==s)return true;
    if(wifi)return false; /* explicitly selected Wi-Fi supersedes wired routing */
    wifi=s;wifi_was_up=true;native_net_clear_route();net_backend_changed();return true;
}
bool native_net_wifi_bound(const struct falcon_wifi_station*s){return s&&wifi==s;}
void native_net_unbind_wifi(struct falcon_wifi_station *s){
    if(wifi!=s||!s)return;
    native_net_clear_route();wifi=0;wifi_was_up=false;
    net_backend_changed();
}
static bool native_send(const u8 *frame,u32 n){
    if(!wifi)return rtl8139_ready()?rtl8139_send(frame,n):e1000e_send(frame,n);
    if(!native_net_ready())return false;
    if(!falcon_station_send(wifi,frame,n)){wifi_tx_errors++;return false;}
    wifi_tx++;wifi_tx_bytes+=n;return true;
}
extern void rtl8139_stats(u32 *,u32 *,u32 *,u32 *,u32 *,u32 *);
void native_net_stats(u32 *tx,u32 *rx,u32 *txb,u32 *rxb,u32 *txe,u32 *rxe){
    if(!wifi){if(rtl8139_ready())rtl8139_stats(tx,rx,txb,rxb,txe,rxe);else e1000e_stats(tx,rx,txb,rxb,txe,rxe);return;}
    if(tx)*tx=wifi_tx;
    if(rx)*rx=wifi_rx;
    if(txb)*txb=wifi_tx_bytes;
    if(rxb)*rxb=wifi_rx_bytes;
    if(txe)*txe=wifi_tx_errors;
    if(rxe)*rxe=0;
}


static u16 rd16(const u8 *p){return (u16)(((u16)p[0]<<8)|p[1]);}
static void wr16(u8 *p,u16 n){p[0]=(u8)(n>>8);p[1]=(u8)n;}
static bool equal(const u8 *a,const u8 *b,u32 n){
    for(u32 i=0;i<n;i++)if(a[i]!=b[i])return false;
    return true;
}
static u16 checksum(const u8 *p,u32 n){
    u32 sum=0;
    for(u32 i=0;i+1<n;i+=2)sum+=(u16)(((u16)p[i]<<8)|p[i+1]);
    if(n&1)sum+=(u16)((u16)p[n-1]<<8);
    while(sum>>16)sum=(sum&0xFFFFu)+(sum>>16);
    return (u16)~sum;
}
static void ethernet(u8 *out,const u8 *dest,u16 protocol){
    k_memcpy(out,dest,6);
    k_memcpy(out+6,native_net_mac(),6);
    wr16(out+12,protocol);
}
static void arp_request(const u8 target[4]){
    u8 p[60];
    k_memset(p,0,sizeof p);
    for(i32 i=0;i<6;i++)p[i]=0xFF;
    ethernet(p,p,0x0806); /* broadcast destination is in first six bytes */
    wr16(p+14,1);wr16(p+16,0x0800);
    p[18]=6;p[19]=4;wr16(p+20,1);
    k_memcpy(p+22,native_net_mac(),6);
    k_memcpy(p+28,guest_ip,4);
    k_memcpy(p+38,target,4);
    (void)native_send(p,60);
}
static void arp_reply(const u8 incoming[42]){
    u8 p[60];k_memset(p,0,sizeof p);
    ethernet(p,incoming+22,0x0806);
    wr16(p+14,1);wr16(p+16,0x0800);
    p[18]=6;p[19]=4;wr16(p+20,2);
    k_memcpy(p+22,native_net_mac(),6);
    k_memcpy(p+28,guest_ip,4);
    k_memcpy(p+32,incoming+22,6);
    k_memcpy(p+38,incoming+28,4);
    (void)native_send(p,60);
}
static void native_receive(const u8 *frame,u32 n){
    if(n<14)return;
    packets_seen++;
    u16 type=rd16(frame+12);
    if(type==0x0806 && n>=42 && rd16(frame+14)==1 &&
       rd16(frame+16)==0x0800 && frame[18]==6 && frame[19]==4 &&
       equal(frame+38,guest_ip,4)){
        u16 op=rd16(frame+20);
        if(op==2){
            k_memcpy(peer_mac,frame+22,6);
            k_memcpy(peer_ip,frame+28,4);
            peer_known=true;
        }else if(op==1)arp_reply(frame);
        return;
    }
    if(type!=0x0800 || n<14+20)return;
    const u8 *ip=frame+14;
    u32 ihl=(u32)(ip[0]&15u)*4u;
    if((ip[0]>>4)!=4 || ihl<20 || ihl>60 || n<14+ihl)return;
    u16 total=rd16(ip+2);
    if(total<ihl||total>n-14 || checksum(ip,ihl)!=0)return;
    /* Drop fragment overlap and unsupported IPv4 options before DHCP too. */
    if(rd16(ip+6)&0x3FFFu)return;
    if(ip[9]==17 && total>=ihl+8 &&
       (equal(ip+16,guest_ip,4) ||
        (ip[16]==255&&ip[17]==255&&ip[18]==255&&ip[19]==255))){
        const u8 *udp=ip+ihl;
        u16 len=rd16(udp+4);
        if(rd16(udp)==67 && rd16(udp+2)==68 &&
           len>=8+240 && len<=total-ihl)
            native_dhcp_receive(udp+8,(u32)len-8u);
    }
    if(!equal(ip+16,guest_ip,4))return;
    if(ip[9]==6 && total>=ihl+20) {
        native_tcp_receive(ip,total);
        return;
    }
    if(ip[9]==17 && total>=ihl+8 && dns_waiting &&
       equal(ip+12,dns_ip,4)){
        const u8 *udp=ip+ihl;
        u16 bytes=rd16(udp+4);
        if(rd16(udp)==53 && rd16(udp+2)==53000 &&
           bytes>=8+12 && bytes<=total-ihl &&
           bytes-8<=sizeof dns_reply &&
           rd16(udp+8)==dns_id) {
            dns_reply_length=(u32)bytes-8u;
            k_memcpy(dns_reply,udp+8,dns_reply_length);
            dns_received=true;
        }
    }
    if(ip[9]==1 && total>=ihl+8){
        const u8 *icmp=ip+ihl;
        u32 bytes=total-ihl;
        if(checksum(icmp,bytes)!=0)return;
        if(icmp[0]==0 && icmp[1]==0 && rd16(icmp+4)==0xFA1Cu &&
           rd16(icmp+6)==echo_sequence)echo_seen=true;
    }
}
bool native_net_init(void){return wifi ? native_net_ready() : (rtl8139_init()||e1000e_init());}
void native_net_dns_server(const u8 addr[4]){
    if(addr)k_memcpy(dns_ip,addr,4);
}
bool native_net_dhcp_broadcast(const u8 *payload,u16 length){
    if(!payload || length<240 || length>500 || !native_net_ready())return false;
    static u8 frame[14+20+8+500];
    static const u8 broadcast[6]={255,255,255,255,255,255};
    k_memset(frame,0,sizeof frame);
    ethernet(frame,broadcast,0x0800);
    u8 *ip=frame+14;
    ip[0]=0x45;wr16(ip+2,(u16)(20u+8u+length));
    ip[8]=64;ip[9]=17; /* src 0.0.0.0 for discovery */
    for(i32 i=0;i<4;i++)ip[16+i]=255;
    wr16(ip+10,checksum(ip,20));
    u8 *udp=ip+20;wr16(udp,68);wr16(udp+2,67);
    wr16(udp+4,(u16)(8u+length));
    k_memcpy(udp+8,payload,length);
    return native_send(frame,14u+20u+8u+length);
}
static void wifi_receive(void *ctx,const falcon_u8 *frame,falcon_size n){
    (void)ctx;if(n>1514u)return;
    wifi_rx++;wifi_rx_bytes+=(u32)n;native_receive(frame,(u32)n);
}
void native_net_poll(void){
    if(!wifi){if(rtl8139_ready())rtl8139_poll(native_receive);else if(e1000e_ready())e1000e_poll(native_receive);return;}
    falcon_station_poll(wifi,wifi_receive,0);
    bool up=native_net_ready();
    if(up!=wifi_was_up){native_net_clear_route();wifi_was_up=up;net_backend_changed();}
}
void native_net_config(u8 ip[4],u8 mask[4],u8 gw[4]){
    if(!equal(guest_ip,ip,4)||!equal(guest_mask,mask,4)||!equal(gateway_ip,gw,4))native_tcp_reset_all();
    k_memcpy(guest_ip,ip,4);k_memcpy(guest_mask,mask,4);k_memcpy(gateway_ip,gw,4);
    peer_known=false;
}
bool native_net_arp_known(void){return peer_known;}
void native_net_arp_mac(u8 out[6]){if(peer_known)k_memcpy(out,peer_mac,6);}
u32 native_net_rx_count(void){return packets_seen;}
bool native_net_ping(const u8 ip[4]){
    if(!native_net_ready())return false;
    /* All addresses outside subnet are resolved through gateway. */
    const u8 *nexthop=ip;
    for(i32 i=0;i<4;i++)if((ip[i]&guest_mask[i])!=(guest_ip[i]&guest_mask[i])){
        nexthop=gateway_ip;break;
    }
    if(!peer_known || !equal(peer_ip,nexthop,4)){
        peer_known=false;
        arp_request(nexthop);
#ifdef FALCON_QEMU_NET_TEST
        outb(0xE9,'a');
#endif
        u32 start=g_ticks;
        while(!peer_known && g_ticks-start<150u && wait_ok())native_net_poll();
        if(!peer_known){
#ifdef FALCON_QEMU_NET_TEST
            extern void rtl8139_debug_dump(void);
            rtl8139_debug_dump();
#endif
            return false;
        }
#ifdef FALCON_QEMU_NET_TEST
        outb(0xE9,'A');
#endif
    }
    u8 packet[14+20+16];
    k_memset(packet,0,sizeof packet);
    ethernet(packet,peer_mac,0x0800);
    u8 *v=packet+14;
    v[0]=0x45;wr16(v+2,36);wr16(v+4,0xF01Cu);
    wr16(v+6,0x4000);v[8]=64;v[9]=1;
    k_memcpy(v+12,guest_ip,4);k_memcpy(v+16,ip,4);
    wr16(v+10,checksum(v,20));
    u8 *ic=v+20;ic[0]=8;ic[1]=0;
    wr16(ic+4,0xFA1C);echo_sequence++;
    wr16(ic+6,echo_sequence);
    ic[8]='F';ic[9]='a';ic[10]='l';ic[11]='c';
    ic[12]='o';ic[13]='n';ic[14]='O';ic[15]='S';
    wr16(ic+2,checksum(ic,16));
    echo_seen=false;
    if(!native_send(packet,sizeof packet))return false;
#ifdef FALCON_QEMU_NET_TEST
    outb(0xE9,'t');
#endif
    u32 start=g_ticks;
    while(!echo_seen && g_ticks-start<200u)native_net_poll();
    if(echo_seen) {
#ifdef FALCON_QEMU_NET_TEST
        outb(0xE9,'E');
#endif
    }
    return echo_seen;
}

/* Name skipping for a received DNS answer. Pointers are accepted only as
 * terminal compression markers and never followed (no need to decode names). */
static bool dns_skip(const u8 *message,u32 total,u32 *pos) {
    u32 p=*pos;
    for(u32 labels=0;labels<128;labels++){
        if(p>=total)return false;
        u8 length=message[p++];
        if(length==0){*pos=p;return true;}
        if((length&0xC0u)==0xC0u){
            if(p>=total)return false;
            p++;*pos=p;return true;
        }
        if(length>63u || p+(u32)length>total)return false;
        p+=(u32)length;
    }
    return false;
}
/* Parse bounded DNS IPv4 answer; accepts CNAME preceding an A record. */
bool native_net_dns_parse(const u8 *packet,u32 length,u16 expected_id,u8 answer[4]){
    if(!packet || !answer || length<12 || rd16(packet)!=expected_id)return false;
    if((rd16(packet+2)&0x818Fu)!=0x8180u)return false; /* QR+RD+RA, no errors */
    u16 questions=rd16(packet+4),answers=rd16(packet+6);
    if(questions!=1 || answers==0 || answers>64)return false;
    u32 pos=12;
    if(!dns_skip(packet,length,&pos) || pos+4>length)return false;
    if(rd16(packet+pos)!=1 || rd16(packet+pos+2)!=1)return false;
    pos+=4;
    for(u32 i=0;i<answers;i++){
        if(!dns_skip(packet,length,&pos) || pos+10>length)return false;
        u16 type=rd16(packet+pos),cl=rd16(packet+pos+2);
        u16 size=rd16(packet+pos+8);
        pos+=10;
        if(pos+(u32)size>length)return false;
        if(type==1 && cl==1 && size==4) {
            k_memcpy(answer,packet+pos,4);
            return true;
        }
        pos+=(u32)size;
    }
    return false;
}
static bool neighbor(const u8 target[4]) {
    if(!wait_ok())return false;
    const u8 *hop=target;
    for(i32 i=0;i<4;i++)if((target[i]&guest_mask[i])!=(guest_ip[i]&guest_mask[i])){
        hop=gateway_ip;break;
    }
    if(peer_known && equal(peer_ip,hop,4))return true;
    peer_known=false;
    arp_request(hop);
    u32 start=g_ticks;
    while(!peer_known && g_ticks-start<150u && wait_ok())native_net_poll();
    return peer_known && equal(peer_ip,hop,4);
}
static bool udp_send(const u8 remote[4],u16 source_port,u16 dest_port,
                     const u8 *payload,u16 bytes){
    if(!native_net_ready() || bytes>512u || !neighbor(remote))return false;
    static u8 frame[14+20+8+512];
    u32 frame_size=14u+20u+8u+(u32)bytes;
    k_memset(frame,0,frame_size);
    ethernet(frame,peer_mac,0x0800);
    u8 *ip=frame+14;
    ip[0]=0x45;
    wr16(ip+2,(u16)(20u+8u+(u32)bytes));
    wr16(ip+4,0xC0DE);wr16(ip+6,0x4000);
    ip[8]=64;ip[9]=17;
    k_memcpy(ip+12,guest_ip,4);k_memcpy(ip+16,remote,4);
    wr16(ip+10,checksum(ip,20));
    u8 *udp=ip+20;
    wr16(udp,source_port);wr16(udp+2,dest_port);
    wr16(udp+4,(u16)(8u+(u32)bytes));
    /* Zero UDP checksum is permitted for IPv4. */
    if(bytes)k_memcpy(udp+8,payload,bytes);
    return native_send(frame,frame_size);
}

/* Native IPv4 output for TCP sockets; shares the verified RTL8139 + ARP
 * transport with UDP/ICMP. No fragmentation, maximum TCP payload 1460. */
bool native_net_ipv4_send(const u8 remote[4],u8 protocol,
                          const u8 *payload,u16 bytes){
    if(!remote||!payload||!bytes||bytes>1460 || !native_net_ready() ||
       !neighbor(remote))return false;
    static u8 ethernet_frame[14+20+1460];
    u32 n=14u+20u+(u32)bytes;
    k_memset(ethernet_frame,0,n);
    ethernet(ethernet_frame,peer_mac,0x0800);
    u8 *ip=ethernet_frame+14;
    ip[0]=0x45;wr16(ip+2,(u16)(20u+bytes));
    wr16(ip+4,(u16)(rdtsc()&65535u));
    wr16(ip+6,0x4000);ip[8]=64;ip[9]=protocol;
    k_memcpy(ip+12,guest_ip,4);
    k_memcpy(ip+16,remote,4);
    wr16(ip+10,checksum(ip,20));
    k_memcpy(ip+20,payload,bytes);
    return native_send(ethernet_frame,n);
}
void native_net_local_ipv4(u8 out[4]){
    if(out)k_memcpy(out,guest_ip,4);
}

bool native_net_dns_query(const char *hostname,u8 address[4]){
    if(!hostname || !address || !native_net_ready()||!wait_ok())return false;
    static u8 request[512];
    k_memset(request,0,sizeof request);
    u32 at=12,seg=0;
    for(u32 j=0;;j++){
        char c=hostname[j];
        if(c!='.' && c!=0){
            if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
                 (c>='0'&&c<='9')||c=='-'))return false;
            if(j>=238 || ++seg>63)return false;
            request[at++]=(u8)c;
            continue;
        }
        if(!seg)return false;
        /* Shift the label bytes right once to prefix length. */
        for(u32 k=at;k>at-seg;k--)request[k]=request[k-1];
        request[at-seg]=(u8)seg;
        at++;seg=0;
        if(c==0)break;
    }
    if(at+5>512)return false;
    request[at++]=0; /* root label */
    wr16(request+at,1);at+=2; /* QTYPE A */
    wr16(request+at,1);at+=2; /* IN */
    dns_id++;
    if(!dns_id)dns_id=1;
    wr16(request,dns_id);
    wr16(request+2,0x0100); /* recursion desired */
    wr16(request+4,1); /* one question */
    dns_waiting=true;dns_received=false;
    if(!udp_send(dns_ip,53000,53,request,(u16)at)){
        dns_waiting=false;return false;
    }
    u32 start=g_ticks;
    while(!dns_received && g_ticks-start<250u && wait_ok())native_net_poll();
    dns_waiting=false;
    if(!dns_received)return false;
    return native_net_dns_parse(dns_reply,dns_reply_length,dns_id,address);
}

bool native_net_parse_ipv4(const char *text,u8 out[4]){
    if(!text||!out)return false;
    i32 index=0;
    for(i32 part=0;part<4;part++){
        if(text[index]<'0'||text[index]>'9')return false;
        u32 val=0,digits=0;
        while(text[index]>='0'&&text[index]<='9'){
            if(++digits>3)return false;
            val=val*10u+(u32)(text[index++]-'0');
        }
        if(val>255)return false;
        out[part]=(u8)val;
        if(part<3){if(text[index++]!='.')return false;}
    }
    return text[index]==0;
}
