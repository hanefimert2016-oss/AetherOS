#include "falcon.h"
#include "rtl8723be_native.h"
#include "wpa2_psk.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static struct falcon_wifi_station station;
static u32 now,scans,connects,dhcps,last_index;
static bool bound,leased,admitted=true,wire,dhcp_ok=true,scan_ok=true,connect_ok=true,station_visible=true;
static u32 lease_seconds=600;
u32 native_dhcp_lease_seconds(void){return lease_seconds;}
static int ready(void*unused){(void)unused;return 1;}
u32 pit_ms(void){return now;}
void pit_sleep(u32 n){now+=n;}
void k_explicit_bzero(void*p,u32 n){memset(p,0,n);}
void k_memcpy(void*d,const void*s,u32 n){memcpy(d,s,n);}
i32 k_strcmp(const char*a,const char*b){return strcmp(a,b);}
int falcon_rtl_native_admitted(void){return admitted;}
const char*falcon_rtl_native_status(void){return "Radio model";}
struct falcon_wifi_station*falcon_rtl_native_station(void){return station_visible?&station:0;}
int falcon_rtl_native_scan(void){scans++;if(!scan_ok)return 0;station.state=FWS_SCAN;station.count=0;return 1;}
int falcon_rtl_native_connect_pmk(falcon_size i,const falcon_u8 p[32]){
    connects++;last_index=(u32)i;for(u32 j=0;j<32;j++)assert(p[j]==0x5a);
    if(!connect_ok)return 0;station.state=FWS_CONNECT;return 1;
}
void falcon_station_disconnect(struct falcon_wifi_station*s){s->state=FWS_IDLE;}
void falcon_station_poll(struct falcon_wifi_station*s,falcon_wifi_ethernet_rx r,void*c){(void)s;(void)r;(void)c;}
const char*falcon_station_error_text(const struct falcon_wifi_station*s){(void)s;return "Model link lost";}
int falcon_wpa2_pmk(const falcon_u8*p,falcon_size n,const falcon_u8*s,falcon_size sn,falcon_u8 out[32]){
    assert(p&&n>=8&&s&&sn);memset(out,0x5a,32);return 1;
}
bool native_net_wifi_bound(const struct falcon_wifi_station*s){return bound&&s==&station;}
bool native_net_bind_wifi(struct falcon_wifi_station*s){assert(s==&station);bound=true;leased=false;return true;}
void native_net_unbind_wifi(struct falcon_wifi_station*s){assert(s==&station);bound=leased=false;}
void net_clear_route(void){leased=false;}
void net_backend_changed(void){}
bool net_init(void){return true;}
bool native_net_wired_link(void){return wire;}
bool native_net_ready(void){return bound?station.state==FWS_UP:wire;}
bool net_connected(void){return leased&&native_net_ready();}
bool net_dhcp(void){dhcps++;if(!dhcp_ok||!native_net_ready())return false;leased=true;return true;}
static void ap(u32 i,const char*name,i32 signal){
    struct falcon_station_ap*a=&station.aps[i];memset(a,0,sizeof *a);
    a->ap.ssid_len=(u8)strlen(name);memcpy(a->ap.ssid,name,a->ap.ssid_len);
    a->ap.rssi_dbm=(falcon_i16)signal;a->ap.privacy=a->ap.psk=a->ap.ccmp=a->ap.rsn=1;a->rsn_len=22;
    if(station.count<=i)station.count=i+1;
}
static void finish_scan(void){station.state=FWS_SCAN_DONE;network_center_tick();}
static void online(void){station.state=FWS_UP;network_center_tick();assert(bound&&leased&&network_center_has_lease());}
int main(void){
    station.radio.ready=ready;
    assert(network_center_scan());ap(0,"Home",-65);
    assert(network_center_scan()&&scans==1&&station.count==1);
    finish_scan();assert(network_center_can_select());
    assert(!network_center_connect(0,(const u8*)"short",5));
    assert(network_center_connect(0,(const u8*)"password",8));online();
    assert(!network_center_scan()&&scans==1&&network_center_has_lease());
    station.state=FWS_ERROR;network_center_tick();assert(!bound&&!leased&&network_center_busy());
    now+=2999;network_center_tick();assert(scans==1);now++;network_center_tick();assert(scans==2);
    ap(0,"Other",-10);ap(1,"Home",-75);ap(2,"Home",-40);finish_scan();
    assert(connects==2&&last_index==2);online();assert(dhcps==2);
    station.state=FWS_ERROR;network_center_tick();now+=3000;network_center_tick();
    ap(0,"Other",-20);finish_scan();assert(connects==2&&!leased);
    now+=6000;network_center_tick();ap(0,"Home",-40);finish_scan();assert(connects==3);online();
    network_center_disconnect();now+=120000;network_center_tick();assert(!bound&&!leased&&connects==3);
    assert(network_center_scan());ap(0,"New",-40);finish_scan();
    assert(network_center_connect(0,(const u8*)"password",8));station.state=FWS_ERROR;network_center_tick();
    now+=120000;network_center_tick();assert(!network_center_busy()&&!leased&&connects==4);
    wire=true;assert(network_center_wired()&&network_center_has_lease());
    wire=false;network_center_tick();assert(!leased&&!network_center_has_lease());
    wire=true;now+=5000;network_center_tick();assert(network_center_has_lease());
    network_center_disconnect();assert(!network_center_has_lease());
    u32 before=scans;
    assert(network_center_scan());ap(0,"First",-50);finish_scan();assert(network_center_can_select());
    assert(network_center_scan()&&scans==before+2&&station.count==0);ap(0,"Second",-40);finish_scan();
    assert(network_center_can_select()&&station.count==1);
    assert(network_center_connect(0,(const u8*)"password",8));
    u32 retry_scans=scans;
    station.state=FWS_ERROR;station.error=FWS_E_TIMEOUT;station.failed_link=FALCON_LINK_AUTH;
    network_center_tick();
    assert(network_center_can_select()&&station.state==FWS_SCAN_DONE&&station.count==1&&scans==retry_scans&&!bound);
    assert(network_center_connect(0,(const u8*)"password",8));
    online();
    u32 before_dhcp=dhcps;
    now+=299999u;network_center_tick();assert(dhcps==before_dhcp&&bound&&leased);
    now++;network_center_tick();assert(dhcps==before_dhcp+1&&bound&&leased);
    /* A failed refresh keeps the prior valid route, then retries. */
    now+=300000u;dhcp_ok=false;network_center_tick();assert(bound&&leased&&network_center_has_lease());
    dhcp_ok=true;now+=5000u;network_center_tick();assert(bound&&leased);
    /* A station no longer exposed by the driver must still be unbound. */
    station_visible=false;station.state=FWS_ERROR;network_center_tick();assert(!bound&&!leased&&network_center_busy());
    station_visible=true;now+=3000u;network_center_tick();ap(0,"Second",-30);finish_scan();online();
    network_center_disconnect();
    puts("PASS Network Center: manual join, lost route, same SSID strongest AP, missing AP retry, cancel, bad auth, wired replug/DHCP, lease refresh and missing-radio detach");return 0;
}
