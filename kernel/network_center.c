/* Single device-level lifecycle, used by installer, lock and desktop.
 * Remember one previously authenticated WPA2 PMK in volatile memory only.
 * New handshake nonce on each attempt; do not persist or expose credentials.
 * Retry ordinary disconnections with a bounded 3..60 s delay, but never
 * override a hardware DMA safety refusal. */
#include "falcon.h"
#include "rtl8723be_native.h"
#include "wpa2_psk.h"
enum {NC_IDLE,NC_SCAN,NC_RESULTS,NC_CONNECT,NC_ONLINE,NC_WAIT,NC_WIRED,NC_WIRED_WAIT};
static u8 pmk[32],ssid[32],ssid_len;
static bool verified,pending,automatic;
static u32 delay_ms,next_ms,lease_retry,lease_end;
static struct falcon_wifi_station *bound_station;
extern u32 native_dhcp_lease_seconds(void);
static i32 state;
static const char*status="Wi-Fi: press F5 to scan, or choose wired Ethernet";
static bool due(u32 t){return (i32)(pit_ms()-t)>=0;}
static bool same(const u8*a,const u8*b,u32 n){for(u32 i=0;i<n;i++)if(a[i]!=b[i])return false;return true;}
const char *network_center_status(void){return status;}
bool network_center_busy(void){return state==NC_CONNECT||state==NC_SCAN||state==NC_WAIT;}
bool network_center_has_lease(void){return (state==NC_ONLINE||state==NC_WIRED)&&net_connected();}
bool network_center_can_select(void){return state==NC_RESULTS;}
void network_center_forget(void){
    k_explicit_bzero(pmk,sizeof pmk);k_explicit_bzero(ssid,sizeof ssid);
    ssid_len=0;verified=pending=automatic=false;delay_ms=0;
}
static void detach(void){
    struct falcon_wifi_station*s=falcon_rtl_native_station();
    /* The driver's public station may disappear after a failed radio
     * stop. Unbind the saved identity without dereferencing it. */
    if(bound_station){native_net_unbind_wifi(bound_station);bound_station=0;}
    else if(s&&native_net_wifi_bound(s))native_net_unbind_wifi(s);
    if(s)falcon_station_disconnect(s);
    lease_retry=lease_end=0;net_clear_route();
}
static void lease_schedule(void){
    u32 seconds=native_dhcp_lease_seconds();
    /* Unknown duration: periodically reacquire rather than use forever.
     * Cap the scheduling horizon to avoid wrap ambiguity. */
    if(!seconds)seconds=600u;
    if(seconds>86400u)seconds=86400u;
    u32 now=pit_ms(),ms=seconds*1000u;
    lease_end=now+ms;lease_retry=now+ms/2u;
}
static bool lease_maintain(void){
    if(!net_connected())return false;
    if(!due(lease_retry))return true;
    if(due(lease_end)){net_clear_route();return false;}
    if(net_dhcp()&&net_connected()){lease_schedule();return true;}
    if(!native_net_ready()||due(lease_end)){net_clear_route();return false;}
    /* A failed refresh does not immediately tear down a valid lease. */
    lease_retry=pit_ms()+5000u;
    if((i32)(lease_retry-lease_end)>0)lease_retry=lease_end;
    return true;
}
static bool scan(bool retry){
    detach();automatic=retry;
    if(!falcon_rtl_native_scan()){status=falcon_rtl_native_status();return false;}
    state=NC_SCAN;status=retry?"Reconnecting: scanning saved Wi-Fi":"Scanning nearby WPA2 networks";return true;
}
static void backoff(void){
    pending=false;detach();
    if(!verified||!falcon_rtl_native_admitted()){
        const char*why=falcon_rtl_native_status();
        bool unsafe=why&&(!k_strcmp(why,"DMA retry limit; reboot required")||!k_strcmp(why,"DMA stop not verified; reboot required"));
        network_center_forget();state=NC_IDLE;status=unsafe?why:"Wi-Fi disconnected. F5 to scan again.";return;
    }
    const char*why=falcon_rtl_native_status();
    if(why&&(k_strcmp(why,"DMA retry limit; reboot required")==0||k_strcmp(why,"DMA stop not verified; reboot required")==0)){
        network_center_forget();state=NC_IDLE;status=why;return;
    }
    if(!delay_ms)delay_ms=3000u;
    next_ms=pit_ms()+delay_ms;delay_ms=delay_ms<30000u?delay_ms*2u:60000u;
    state=NC_WAIT;automatic=true;status="Wi-Fi lost. Reconnecting automatically (F6 cancels).";
}
bool network_center_scan(void){
    /* A second F5 while a scan is running must not tear down its radio
     * state, DMA ownership or partially collected scan results. */
    if(state==NC_SCAN){
        if(automatic){network_center_forget();status="Scanning nearby WPA2 networks";}
        return true;
    }
    if(state==NC_CONNECT){status="WPA2 authentication in progress; F6 cancels";return false;}
    if(state==NC_ONLINE&&native_net_ready()){
        status="Wi-Fi link active. F6 disconnects before a new scan.";return false;
    }
    network_center_forget();
    if(!scan(false)){state=NC_IDLE;return false;}return true;
}
bool network_center_connect(u32 index,const u8*password,u32 length){
    struct falcon_wifi_station*s=falcon_rtl_native_station();
    if(state!=NC_RESULTS||!s||s->state!=FWS_SCAN_DONE||index>=s->count||!password||length<8||length>63){
        status="Select a scanned network; WPA2 password needs 8-63 characters";return false;
    }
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
static void wired_wait(const char*message){state=NC_WIRED_WAIT;next_ms=pit_ms()+5000u;status=message;}
static bool wired_dhcp(void){
    net_clear_route();
    if(!native_net_wired_link()){wired_wait("Ethernet cable unplugged; waiting for link");return false;}
    if(!net_dhcp()||!net_connected()){wired_wait("Ethernet DHCP failed; will retry");return false;}
    state=NC_WIRED;lease_schedule();status="Ethernet connected; DHCP lease acquired";return true;
}
bool network_center_wired(void){
    network_center_disconnect();
    extern void net_backend_changed(void);
    net_backend_changed();
    if(!net_init()){status="No supported Ethernet device";return false;}
    u32 started=pit_ms();while(!native_net_wired_link()&&pit_ms()-started<1500u)pit_sleep(10);
    return wired_dhcp();
}
void network_center_tick(void){
    struct falcon_wifi_station*s=falcon_rtl_native_station();
    if(state==NC_WIRED){if(!native_net_wired_link()){net_clear_route();wired_wait("Ethernet cable unplugged; waiting for link");}else if(!lease_maintain())wired_wait("Ethernet IP lease expired; reacquiring");return;}
    if(state==NC_WIRED_WAIT){if(due(next_ms)){if(native_net_wired_link())(void)wired_dhcp();else next_ms=pit_ms()+5000u;}return;}
    if(state==NC_WAIT){if(due(next_ms)&&!scan(true))backoff();return;}
    if(state==NC_IDLE||state==NC_RESULTS){
        /* Drain stale frames while displaying scan results or entering a password. */
        if(s&&!native_net_wifi_bound(s))falcon_station_poll(s,0,0);
        if(state==NC_RESULTS&&(!s||s->state!=FWS_SCAN_DONE)){state=NC_IDLE;status="Scan results expired. F5 to scan again.";}
        return;
    }
    if(!s){backoff();return;}
    if(!native_net_wifi_bound(s))falcon_station_poll(s,0,0);
    if(s->state==FWS_ERROR){
        const char*why=s->radio.ready(s->radio.ctx)?falcon_station_error_text(s):falcon_rtl_native_status();
        /* A response timeout alone is not a DMA fault. Retain only genuine
         * results on a healthy unbound station. Require fresh WPA2 credentials. */
        if(!verified&&state==NC_CONNECT&&s->error==FWS_E_TIMEOUT&&
           (s->failed_link==FALCON_LINK_AUTH||s->failed_link==FALCON_LINK_ASSOC)&&
           s->count&&!s->polling&&s->radio.ready(s->radio.ctx)&&
           !native_net_wifi_bound(s)){
            network_center_forget();s->state=FWS_SCAN_DONE;
            state=NC_RESULTS;status=why;return;
        }
        if(!verified){network_center_disconnect();status=why;}else backoff();
        return;
    }
    if(state==NC_SCAN&&s->state==FWS_SCAN_DONE){
        if(!automatic){state=NC_RESULTS;status=s->count?"Select a network and enter its password":"No visible networks; F5 to rescan";return;}
        /* Prefer the strongest matching WPA2 AP, not the first beacon. */
        i32 best=-1;
        for(u32 i=0;i<s->count;i++){struct falcon_station_ap*a=&s->aps[i];
            if(a->ap.ssid_len==ssid_len&&same(a->ap.ssid,ssid,ssid_len)&&a->ap.privacy&&a->ap.rsn&&a->ap.psk&&a->ap.ccmp&&a->rsn_len){
                if(best<0||a->ap.rssi_dbm>s->aps[best].ap.rssi_dbm)best=(i32)i;
            }
        }
        if(best>=0&&falcon_rtl_native_connect_pmk((u32)best,pmk)){state=NC_CONNECT;status="Reconnecting WPA2";return;}
        backoff();return;
    }
    if(s->state==FWS_UP){
        if(pending){verified=true;pending=false;}
        if(!native_net_wifi_bound(s)&&!native_net_bind_wifi(s)){backoff();return;}
        bound_station=s;
        if(state!=NC_ONLINE){
            if(net_dhcp()&&native_net_ready()&&net_connected()){state=NC_ONLINE;delay_ms=0;lease_schedule();status="Wi-Fi connected; DHCP lease acquired";return;}
            backoff();return;
        }
        if(!lease_maintain()){
            /* Preserve WPA2 association if only the IP lease was lost. */
            if(native_net_ready()&&net_dhcp()&&net_connected()){lease_schedule();status="Wi-Fi connected; IP lease reacquired";return;}
            backoff();return;
        }
    }else if(state==NC_ONLINE){backoff();}
}
