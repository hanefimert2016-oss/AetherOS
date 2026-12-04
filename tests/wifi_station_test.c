#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "wifi_station.h"
static const falcon_u8 ap[]={2,1,2,3,4,5},sta[]={2,6,7,8,9,10};
struct model { unsigned now,chan,tx,nrx,rxn,ready,tune_fail,rx_fail,tx_fail;falcon_u8 in[256],out[256];falcon_size outn; };
static int ready(void*p){return ((struct model*)p)->ready;}
static int channel(void*p,unsigned ch){struct model*m=p;m->chan=ch;return !m->tune_fail&&(ch==1||ch==6);}
static int tx(void*p,const falcon_u8*f,falcon_size n){struct model*m=p;assert(n<=sizeof m->out);memcpy(m->out,f,n);m->outn=n;m->tx++;return !m->tx_fail;}
static int rx(void*p,falcon_u8*f,falcon_size cap,falcon_size*n,falcon_i16*rssi){struct model*m=p;if(m->rx_fail)return -1;if(!m->rxn)return 0;assert(m->rxn<=cap);memcpy(f,m->in,m->rxn);*n=m->rxn;*rssi=-42;m->rxn=0;m->nrx++;return 1;}
static int rng(void*p,falcon_u8*f,falcon_size n){(void)p;memset(f,0x83,n);return 1;}
static falcon_u32 ms(void*p){return ((struct model*)p)->now;}
static void mgmt(struct model*m,unsigned fc){memset(m->in,0,sizeof m->in);m->in[0]=fc;memcpy(m->in+4,sta,6);memcpy(m->in+10,ap,6);memcpy(m->in+16,ap,6);}
int main(void){
 struct model m={0};m.ready=1;
 struct falcon_wifi_radio r={&m,ready,channel,tx,rx,rng,ms,{2,6,7,8,9,10},(1u<<0)|(1u<<5)};
 struct falcon_wifi_station s={0};assert(falcon_station_init(&s,&r));
 assert(falcon_station_scan(&s)&&m.chan==1);
 mgmt(&m,0x80);m.in[34]=0x10;
 falcon_u8 ie[]={0,4,'T','e','s','t',3,1,1,48,20,1,0,0,15,172,4,1,0,0,15,172,4,1,0,0,15,172,2,0,0};
 memcpy(m.in+36,ie,sizeof ie);m.rxn=36+sizeof ie;
 falcon_station_poll(&s,0,0);assert(s.count==1&&s.aps[0].ap.ssid_len==4&&m.tx==0&&s.scan_frames==1&&s.scan_beacons==1);
 m.now=FALCON_SCAN_DWELL_MS;falcon_station_poll(&s,0,0);assert(m.chan==6);
 m.now=2*FALCON_SCAN_DWELL_MS;falcon_station_poll(&s,0,0);assert(s.state==FWS_SCAN_DONE);
 unsigned drained=m.nrx;mgmt(&m,0x80);m.rxn=24;
 falcon_station_poll(&s,0,0);assert(m.nrx==drained+1&&s.count==1&&s.scan_frames==1&&m.tx==0);
 assert(falcon_station_connect(&s,0,(const falcon_u8*)"password",8));
 assert(s.state==FWS_CONNECT&&m.chan==1&&m.tx==1&&m.out[0]==0xb0);
 m.now+=FALCON_AUTH_RETRY_MS;falcon_station_poll(&s,0,0);
 assert(s.auth_attempts==2&&m.tx==2&&m.out[0]==0xb0&&s.link.state==FALCON_LINK_AUTH);
 m.now+=FALCON_AUTH_RETRY_MS;mgmt(&m,0xb0);m.in[26]=2;m.rxn=30;
 falcon_station_poll(&s,0,0);assert(s.link.state==FALCON_LINK_ASSOC&&m.tx==3&&m.out[0]==0);
 mgmt(&m,0x10);m.in[28]=1;m.in[29]=0xc0;m.rxn=30;
 falcon_station_poll(&s,0,0);assert(s.link.state==FALCON_LINK_EAPOL&&s.state==FWS_CONNECT);
 falcon_u8 eth[60]={0};assert(!falcon_station_send(&s,eth,sizeof eth));
 m.now+=15001;falcon_station_poll(&s,0,0);assert(s.state==FWS_ERROR&&s.error==FWS_E_TIMEOUT&&s.link.wpa.state==FALCON_WPA_EMPTY);
 drained=m.nrx;mgmt(&m,0x80);m.rxn=24;
 falcon_station_poll(&s,0,0);
 assert(m.nrx==drained+1&&s.state==FWS_ERROR&&s.error==FWS_E_TIMEOUT);
 falcon_station_disconnect(&s);
 unsigned start=m.now,tx_before=m.tx;
 assert(falcon_station_scan(&s)&&s.scan_pass==1&&m.chan==1);
 unsigned scan_deadline=s.deadline;assert(falcon_station_scan(&s)&&s.deadline==scan_deadline&&s.channel==1);
 mgmt(&m,0x80);m.rxn=24;falcon_station_poll(&s,0,0);
 assert(s.scan_frames==1&&s.scan_beacons==1&&s.scan_rejected==1&&!s.count);
 m.now=start+FALCON_SCAN_DWELL_MS;falcon_station_poll(&s,0,0);assert(m.chan==6);
 m.now+=FALCON_SCAN_DWELL_MS;falcon_station_poll(&s,0,0);assert(m.chan==1&&s.scan_pass==2);
 m.now+=FALCON_SCAN_RETRY_DWELL_MS;falcon_station_poll(&s,0,0);assert(m.chan==6);
 m.now+=FALCON_SCAN_RETRY_DWELL_MS;falcon_station_poll(&s,0,0);assert(s.state==FWS_SCAN_DONE&&!s.count&&m.tx==tx_before);
 /* Failed second sweep preserves the stage/channel, not a generic
  * association error. A later scan starts a new state cleanly. */
 assert(falcon_station_scan(&s));m.tune_fail=1;
 m.now+=FALCON_SCAN_DWELL_MS;falcon_station_poll(&s,0,0);
 assert(s.state==FWS_ERROR&&s.error==FWS_E_TUNE&&s.failed_from==FWS_SCAN&&s.failed_channel==6);
 assert(!strcmp(falcon_station_error_text(&s),"RF channel change failed"));
 m.tune_fail=0;assert(falcon_station_scan(&s));m.rx_fail=1;
 falcon_station_poll(&s,0,0);
 assert(s.state==FWS_ERROR&&s.error==FWS_E_RX&&s.failed_from==FWS_SCAN);
 m.rx_fail=0;assert(falcon_station_scan(&s));
 mgmt(&m,0x80);m.in[34]=0x10;memcpy(m.in+36,ie,sizeof ie);m.rxn=36+sizeof ie;
 falcon_station_poll(&s,0,0);assert(s.count==1);
 m.now+=FALCON_SCAN_DWELL_MS;falcon_station_poll(&s,0,0);
 m.now+=FALCON_SCAN_DWELL_MS;falcon_station_poll(&s,0,0);
 assert(s.state==FWS_SCAN_DONE&&s.count==1);
 falcon_u8 cached[32];memset(cached,0x51,sizeof cached);
 assert(falcon_station_connect_pmk(&s,0,cached));
 assert(!memcmp(s.link.wpa.pmk,cached,32));
 for(unsigned k=1;k<=FALCON_AUTH_ATTEMPTS;k++){m.now+=FALCON_AUTH_RETRY_MS;falcon_station_poll(&s,0,0);}
 assert(s.state==FWS_ERROR&&s.error==FWS_E_TIMEOUT&&s.failed_link==FALCON_LINK_AUTH);
 assert(falcon_station_scan(&s));
 mgmt(&m,0x80);m.in[34]=0x10;memcpy(m.in+36,ie,sizeof ie);m.rxn=36+sizeof ie;
 falcon_station_poll(&s,0,0);
 m.now+=FALCON_SCAN_DWELL_MS;falcon_station_poll(&s,0,0);
 m.now+=FALCON_SCAN_DWELL_MS;falcon_station_poll(&s,0,0);
 assert(s.state==FWS_SCAN_DONE&&s.count==1);
 m.tx_fail=1;assert(!falcon_station_connect(&s,0,(const falcon_u8*)"password",8));
 assert(s.state==FWS_ERROR&&s.error==FWS_E_TX&&s.failed_from==FWS_CONNECT&&s.failed_link==FALCON_LINK_AUTH);
 m.tx_fail=0;assert(falcon_station_scan(&s)&&s.error==FWS_E_NONE&&s.count==0);
 /* A brief RX stall is not a disconnect, while a real idle timeout
  * still closes the controlled port. Model state only; no RF claim. */
 s.state=FWS_UP;s.last_beacon=m.now;s.link.state=FALCON_LINK_UP;
 m.now+=6000;falcon_station_poll(&s,0,0);assert(s.state==FWS_UP);
 m.now+=FALCON_LINK_IDLE_MS-6000u;falcon_station_poll(&s,0,0);
 assert(s.state==FWS_ERROR&&s.error==FWS_E_TIMEOUT&&s.link.wpa.state==FALCON_WPA_EMPTY);
 falcon_station_disconnect(&s);m.ready=0;assert(!falcon_station_scan(&s));
 puts("PASS: passive scan, actual parsed SSID, channel dwell, auth/association, closed controlled port and timeout (radio model)");
 return 0;
}
