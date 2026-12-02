/* Desktop Wi-Fi lifecycle, no persistent credentials or background DMA reset.
 * One explicitly chosen WPA2 profile; only reconnect a previously authenticated
 * SSID, using the cached PMK with fresh random handshake nonces. Never retain
 * the raw password and never try a different SSID without explicit consent. */
#include "falcon.h"
#include "rtl8723be_native.h"
#include "wpa2_psk.h"
enum {NC_IDLE,NC_SCAN,NC_CONNECT,NC_ONLINE,NC_WAIT,NC_WIRED};
static u8 pmk[32],ssid[32],ssid_len;
static bool verified,pending,automatic;
static u32 attempt,next_ms;
static i32 state;
static const char*status="Wi-Fi: press F5 to scan, or choose wired Ethernet";
static bool due(u32 t){return (i32)(pit_ms()-t)>=0;}
static bool same(const u8*a,const u8*b,u32 n){for(u32 i=0;i<n;i++)if(a[i]!=b[i])return false;return true;}
const char *network_center_status(void){return status;}
bool network_center_busy(void){return state==NC_CONNECT||state==NC_SCAN;}
void network_center_forget(void){k_explicit_bzero(pmk,sizeof pmk);k_explicit_bzero(ssid,sizeof ssid);ssid_len=0;verified=pending=automatic=false;attempt=0;}
static void detach(void){
    struct falcon_wifi_station*s=falcon_rtl_native_station();
    if(s){if(native_net_wifi_bound(s))native_net_unbind_wifi(s);falcon_station_disconnect(s);}
}
static bool scan(bool retry){
    detach();automatic=retry;
    if(!falcon_rtl_native_scan()){status=falcon_rtl_native_status();return false;}
    state=NC_SCAN;status=retry?"Reconnecting: scanning saved Wi-Fi":"Scanning nearby WPA2 networks";return true;
}
static void backoff(void){
    pending=false;
    if(!verified||attempt>=5){network_center_forget();state=NC_IDLE;automatic=false;status="Wi-Fi disconnected. F5 to scan again.";return;}
    next_ms=pit_ms()+(3000u<<attempt);attempt++;state=NC_WAIT;automatic=true;status="Wi-Fi lost. Automatic reconnect scheduled.";
}
bool network_center_scan(void){
    network_center_forget();
    if(!scan(false)){state=NC_IDLE;return false;}return true;
}
bool network_center_connect(u32 index,const u8*password,u32 length){
    struct falcon_wifi_station*s=falcon_rtl_native_station();
    if(!s||s->state!=FWS_SCAN_DONE||index>=s->count||!password||length<8||length>63)return false;
    struct falcon_station_ap*a=&s->aps[index];
    if(!a->ap.privacy||!a->ap.psk||!a->ap.ccmp||!a->ap.rsn||!a->rsn_len||!a->ap.ssid_len){status="Only WPA2-Personal AES/CCMP is supported";return false;}
    network_center_forget();
    if(!falcon_wpa2_pmk(password,length,a->ap.ssid,a->ap.ssid_len,pmk)){network_center_forget();status="Invalid WPA2 password";return false;}
    ssid_len=a->ap.ssid_len;k_memcpy(ssid,a->ap.ssid,ssid_len);
    if(!falcon_rtl_native_connect_pmk(index,pmk)){status=falcon_rtl_native_status();network_center_forget();return false;}
    state=NC_CONNECT;pending=true;status="Authenticating WPA2; waiting for DHCP";return true;
}
void network_center_disconnect(void){
    network_center_forget();detach();state=NC_IDLE;status="Disconnected by user";
}
bool network_center_wired(void){
    network_center_disconnect();
    extern void net_backend_changed(void);
    net_backend_changed(); /* retry previously absent devices on explicit F7 */
    if(!net_init()){status="No supported Ethernet device";return false;}
    u32 started=pit_ms();while(!native_net_wired_link()&&pit_ms()-started<1500u)pit_sleep(10);
    if(!native_net_wired_link()){status="No active supported Ethernet link";return false;}
    /* Explicit wired DHCP even when legacy QEMU default addresses exist. */
    net_set_ip("0.0.0.0");net_set_gateway("0.0.0.0");net_set_netmask("0.0.0.0");
    if(!net_dhcp()){status="Ethernet link up, DHCP failed";return false;}
    state=NC_WIRED;status="Ethernet connected; DHCP lease acquired";return true;
}
void network_center_tick(void){
    struct falcon_wifi_station*s=falcon_rtl_native_station();
    if(state==NC_WIRED){if(!native_net_wired_link()){state=NC_IDLE;native_tcp_reset_all();net_set_ip("0.0.0.0");net_set_gateway("0.0.0.0");status="Ethernet link lost; F7 to renew DHCP";}return;}
    if(state==NC_WAIT){if(due(next_ms)&&!scan(true))backoff();return;}
    if(state==NC_IDLE)return;
    if(!s){backoff();return;}
    if(!native_net_wifi_bound(s))falcon_station_poll(s,0,0);
    if(s->state==FWS_ERROR){if(native_net_wifi_bound(s))native_net_unbind_wifi(s);if(!verified){status=falcon_station_error_text(s);network_center_forget();state=NC_IDLE;}else backoff();return;}
    if(state==NC_SCAN&&s->state==FWS_SCAN_DONE){
        if(!automatic){state=NC_IDLE;status=s->count?"Select a network and enter its password":"No visible networks; F5 to rescan";return;}
        for(u32 i=0;i<s->count;i++){struct falcon_station_ap*a=&s->aps[i];
            if(a->ap.ssid_len==ssid_len&&same(a->ap.ssid,ssid,ssid_len)&&a->ap.rsn&&a->ap.psk&&a->ap.ccmp&&a->rsn_len){
                if(falcon_rtl_native_connect_pmk(i,pmk)){state=NC_CONNECT;status="Reconnecting WPA2";return;}break;
            }
        }backoff();return;
    }
    if(s->state==FWS_UP){
        if(pending){verified=true;pending=false;}
        if(!native_net_wifi_bound(s)&&!native_net_bind_wifi(s)){backoff();return;}
        if(state!=NC_ONLINE){
            if(k_strcmp(net_ip_addr(),"0.0.0.0")!=0&&k_strcmp(net_gateway(),"0.0.0.0")!=0){
                state=NC_ONLINE;attempt=0;status="Wi-Fi connected; DHCP lease acquired";return;
            }
            if(net_dhcp()&&native_net_ready()){state=NC_ONLINE;attempt=0;status="Wi-Fi connected; DHCP lease acquired";return;}
            status="Wi-Fi associated but DHCP failed";backoff();return;
        }
    }else if(state==NC_ONLINE){backoff();}
}
