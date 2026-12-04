/* Original FalconOS passive scanner + WPA2 station controller.
 * Single-threaded; never permits plaintext IP data or reports a fabricated AP. */
#include "wifi_station.h"
#include "wpa2_psk.h"
typedef falcon_u8 U;typedef falcon_size N;typedef falcon_u32 T;
static void copy(U*d,const U*s,N n){while(n--)*d++=*s++;}
static int eq(const U*a,const U*b,N n){while(n--)if(*a++!=*b++)return 0;return 1;}
static int validmac(const U*m){unsigned x=0;for(unsigned k=0;k<6;k++)x|=m[k];return x&&!(m[0]&1);}
static int expired(T now,T deadline){return (T)(now-deadline)<0x80000000u;}
static int available(struct falcon_wifi_station*s){return s&&s->initialized&&s->radio.ready(s->radio.ctx);}
static void fail(struct falcon_wifi_station*s,enum falcon_station_error e){
 s->failed_from=s->state;s->failed_link=s->link.state;
 if(e!=FWS_E_TUNE)s->failed_channel=s->channel;
 falcon_wifi_link_end(&s->link);s->state=FWS_ERROR;s->error=e;
}
const char *falcon_station_error_text(const struct falcon_wifi_station*s){
 if(!s)return "No station";
 switch(s->error){
  case FWS_E_TUNE:return "RF channel change failed";
  case FWS_E_RX:return "RX descriptor transport failed";
  case FWS_E_TX:return "TX submission failed";
  case FWS_E_RADIO:return "Radio not ready";
  case FWS_E_AUTH:return "AP rejected authentication/association";
  case FWS_E_RANDOM:return "Secure random unavailable";
  case FWS_E_SECURITY:return "Unsupported WPA2 security";
  case FWS_E_TIMEOUT:
   if(s->failed_from==FWS_UP)return "No AP beacon or authenticated data within timeout";
   if(s->failed_link==FALCON_LINK_AUTH)return "Authentication response timeout";
   if(s->failed_link==FALCON_LINK_ASSOC)return "Association response timeout";
   return "WPA2 handshake timeout";
  default:return "No station error";
 }
}
void falcon_station_disconnect(struct falcon_wifi_station*s){if(!s||s->polling)return;falcon_wifi_link_end(&s->link);s->state=FWS_IDLE;s->error=FWS_E_NONE;}
int falcon_station_init(struct falcon_wifi_station*s,const struct falcon_wifi_radio*r){
 if(!s||!r||!r->ready||!r->channel||!r->tx||!r->rx||!r->rng||!r->ms||!validmac(r->mac)||!(r->allowed_channels&0x1fff)||r->allowed_channels&~0x1fffu)return 0;
 struct falcon_wifi_radio copy_radio=*r;falcon_wifi_secret_clear(s,sizeof *s);s->radio=copy_radio;s->initialized=1;return 1;
}
static int next_channel(struct falcon_wifi_station*s){
 unsigned ch=s->channel+1;
 while(ch<=13&&!(s->radio.allowed_channels&(1u<<(ch-1))))ch++;
 if(ch>13){
  if(!s->count&&s->scan_pass==1){
   s->scan_pass=2;ch=1;
   while(ch<=13&&!(s->radio.allowed_channels&(1u<<(ch-1))))ch++;
  }else{s->state=FWS_SCAN_DONE;return 1;}
 }
 if(!s->radio.channel(s->radio.ctx,ch)){s->failed_channel=ch;fail(s,FWS_E_TUNE);return 0;}
 s->channel=ch;s->deadline=s->radio.ms(s->radio.ctx)+(s->scan_pass==1?FALCON_SCAN_DWELL_MS:FALCON_SCAN_RETRY_DWELL_MS);return 1;
}
int falcon_station_scan(struct falcon_wifi_station*s){
 if(!available(s)||s->polling||s->state==FWS_CONNECT||s->state==FWS_UP)return 0;
 if(s->state==FWS_SCAN)return 1; /* preserve active radio scan and DMA ownership */
 falcon_wifi_link_end(&s->link);s->count=0;s->channel=0;s->state=FWS_SCAN;s->error=FWS_E_NONE;
 s->scan_pass=1;s->scan_frames=s->scan_beacons=s->scan_rejected=s->scan_hidden=s->scan_mismatch=0;
 s->failed_from=FWS_IDLE;s->failed_link=FALCON_LINK_DOWN;s->failed_channel=0;
 return next_channel(s);
}
static void learn(struct falcon_wifi_station*s,const U*f,N n,falcon_i16 rssi){
 s->scan_frames++;
 if(n<2||(f[0]!=0x80&&f[0]!=0x50))return;
 s->scan_beacons++;
 struct falcon_wifi_ap a;
 if(!falcon_wifi_parse(f,n,rssi,&a)){s->scan_rejected++;return;}
 /* An absent DS channel is filled from the actual tuned channel. A
  * contradictory advertised channel is not accepted. Hidden SSIDs require
  * manual support, so do not pretend they are connectable. */
 if(a.channel&&a.channel!=s->channel){s->scan_mismatch++;return;}
 a.channel=(U)s->channel;
 if(!a.ssid_len){s->scan_hidden++;return;}
 const U*rsn=0;N rn=0;
 for(N off=36;off+2<=n;){N len=f[off+1]+2u;if(len>n-off)return;if(f[off]==48){rsn=f+off;rn=len;}off+=len;}
 N pos=0;while(pos<s->count&&!eq(s->aps[pos].ap.bssid,a.bssid,6))pos++;
 if(pos==s->count){if(s->count==FALCON_WIFI_SCAN_MAX)return;s->count++;}
 struct falcon_station_ap*entry=&s->aps[pos];entry->ap=a;entry->rsn_len=0;
 if(rsn&&rn<=sizeof entry->rsn){copy(entry->rsn,rsn,rn);entry->rsn_len=(falcon_u16)rn;}
}
int falcon_station_connect_pmk(struct falcon_wifi_station*s,N index,const U pmk[32]){
 if(!available(s)||s->polling||s->state!=FWS_SCAN_DONE||index>=s->count||!pmk)return 0;
 const struct falcon_station_ap*a=&s->aps[index];U nonce[32],frame[256];int ok=0;
 if(!a->ap.privacy||!a->ap.rsn||!a->ap.psk||!a->ap.ccmp||!a->rsn_len){s->error=FWS_E_SECURITY;return 0;}
 if(!s->radio.rng(s->radio.ctx,nonce,32)){s->error=FWS_E_RANDOM;goto done;}
 N n=falcon_wifi_link_begin(&s->link,pmk,a->ap.bssid,s->radio.mac,nonce,a->ap.ssid,a->ap.ssid_len,a->rsn,a->rsn_len,frame,sizeof frame);
 if(!n){s->error=FWS_E_SECURITY;goto done;}
 s->state=FWS_CONNECT;
 if(!s->radio.channel(s->radio.ctx,a->ap.channel)){s->failed_channel=a->ap.channel;fail(s,FWS_E_TUNE);goto done;}
 s->channel=a->ap.channel;
 if(!s->radio.tx(s->radio.ctx,frame,n)){fail(s,FWS_E_TX);goto done;}
 s->auth_attempts=1;s->deadline=s->radio.ms(s->radio.ctx)+FALCON_AUTH_RETRY_MS;s->error=FWS_E_NONE;ok=1;
done:
 falcon_wifi_secret_clear(nonce,sizeof nonce);
 falcon_wifi_secret_clear(frame,sizeof frame);if(!ok)falcon_wifi_link_end(&s->link);return ok;
}
int falcon_station_connect(struct falcon_wifi_station*s,N index,const U*pass,N len){
 if(!available(s)||s->polling||s->state!=FWS_SCAN_DONE||index>=s->count||!pass)return 0;
 U pmk[32];const struct falcon_station_ap*a=&s->aps[index];
 int ok=falcon_wpa2_pmk(pass,len,a->ap.ssid,a->ap.ssid_len,pmk);
 if(ok)ok=falcon_station_connect_pmk(s,index,pmk);else s->error=FWS_E_SECURITY;
 falcon_wifi_secret_clear(pmk,sizeof pmk);return ok;
}
static void receive(struct falcon_wifi_station*s,const U*f,N n,falcon_i16 rssi,falcon_wifi_ethernet_rx consume,void*ctx){
 if(s->state==FWS_SCAN){learn(s,f,n,rssi);return;}
 if(s->state!=FWS_CONNECT&&s->state!=FWS_UP)return;
 if(n<24)return;
 U response[1600];N got=0;
 enum falcon_wifi_link_state previous=s->link.state;
 if((f[0]&15)==0){
  if((f[0]==0x80||f[0]==0x50)&&eq(f+10,s->link.wpa.ap,6)&&eq(f+16,s->link.wpa.ap,6)){
   struct falcon_wifi_ap ap;if(falcon_wifi_parse(f,n,rssi,&ap))s->last_beacon=s->radio.ms(s->radio.ctx);
   return;
  }
  got=falcon_wifi_link_mgmt(&s->link,f,n,response,sizeof response);
  if(s->link.state==FALCON_LINK_DOWN){fail(s,FWS_E_AUTH);return;}
 }else if((f[0]&15)==8&&!(f[1]&0x40)){
  got=falcon_wifi_link_eapol(&s->link,f,n,response,sizeof response);
 }else if(s->state==FWS_UP){
  got=falcon_wifi_link_rx(&s->link,f,n,response,sizeof response);
  /* CCMP-verified data from the bound AP also proves link activity. */
  if(got){s->last_beacon=s->radio.ms(s->radio.ctx);if(consume)consume(ctx,response,got);}
  falcon_wifi_secret_clear(response,sizeof response);return;
 }
 if(got){
  if(!s->radio.tx(s->radio.ctx,response,got)){fail(s,FWS_E_TX);}
  else if(s->link.wpa.state==FALCON_WPA_M4_PENDING&&falcon_wifi_link_m4_sent(&s->link)){
   s->state=FWS_UP;s->last_beacon=s->radio.ms(s->radio.ctx);
  }
 }
 if(s->state==FWS_CONNECT&&s->link.state!=previous)s->deadline=s->radio.ms(s->radio.ctx)+15000u;
 falcon_wifi_secret_clear(response,sizeof response);
}
static void auth_retry(struct falcon_wifi_station*s){
 U frame[30];N n=falcon_wifi_link_auth_request(&s->link,frame,sizeof frame);
 if(!n||!s->radio.tx(s->radio.ctx,frame,n))fail(s,FWS_E_TX);
 else{s->auth_attempts++;s->deadline=s->radio.ms(s->radio.ctx)+FALCON_AUTH_RETRY_MS;}
 falcon_wifi_secret_clear(frame,sizeof frame);
}
void falcon_station_poll(struct falcon_wifi_station*s,falcon_wifi_ethernet_rx consume,void*ctx){
 if(!s||!s->initialized||s->polling)return;
 /* Drain in AP selection, password entry and protocol-error states. */
 int quiet=s->state==FWS_IDLE||s->state==FWS_ERROR||s->state==FWS_SCAN_DONE;
 if(!available(s)){if(!quiet||s->state==FWS_SCAN_DONE)fail(s,FWS_E_RADIO);return;}
 s->polling=1;U frame[4096];
 for(unsigned k=0;k<64&&(quiet||s->state!=FWS_ERROR);k++){
  N n=0;falcon_i16 rssi=0;int r=s->radio.rx(s->radio.ctx,frame,sizeof frame,&n,&rssi);
  if(r<0||n>sizeof frame){if(s->state!=FWS_ERROR)fail(s,FWS_E_RX);break;}if(!r)break;
  if(n&&!quiet)receive(s,frame,n,rssi,consume,ctx);
 }
 T now=s->radio.ms(s->radio.ctx);
 if(s->state==FWS_CONNECT&&expired(now,s->deadline)){
  if(s->link.state==FALCON_LINK_AUTH&&s->auth_attempts<FALCON_AUTH_ATTEMPTS)auth_retry(s);
  else fail(s,FWS_E_TIMEOUT);
 }
 if(s->state==FWS_UP&&expired(now,s->last_beacon+FALCON_LINK_IDLE_MS))fail(s,FWS_E_TIMEOUT);
 if(s->state==FWS_SCAN&&expired(now,s->deadline))(void)next_channel(s);
 falcon_wifi_secret_clear(frame,sizeof frame);s->polling=0;
}
int falcon_station_send(struct falcon_wifi_station*s,const U*eth,N n){
 if(!available(s)||s->state!=FWS_UP)return 0;
 U frame[1550];N len=falcon_wifi_link_tx(&s->link,eth,n,frame,sizeof frame);
 int ok=len&&s->radio.tx(s->radio.ctx,frame,len);falcon_wifi_secret_clear(frame,sizeof frame);return ok;
}
