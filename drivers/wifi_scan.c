/* IEEE 802.11 beacon/RSN parsing. No RF transport. */
#include "wifi_scan.h"
static unsigned le16(const falcon_u8 *p){return (unsigned)p[0]|((unsigned)p[1]<<8);}
static int bytes_eq(const falcon_u8 *a,const falcon_u8 *b,falcon_size n){while(n--)if(*a++!=*b++)return 0;return 1;}
static int suite(const falcon_u8 *p,unsigned type){return p[0]==0 && p[1]==0x0f && p[2]==0xac && p[3]==type;}
static int parse_rsn(const falcon_u8 *p,falcon_size n,struct falcon_wifi_ap *a){
 if(n<8 || le16(p)!=1)return 0;
 p+=6;n-=6;
 unsigned pair=le16(p);p+=2;n-=2;
 if(!pair || pair>n/4)return 0;
 for(unsigned i=0;i<pair;i++,p+=4,n-=4)if(suite(p,4))a->ccmp=1;
 if(n<2)return 0;
 unsigned akm=le16(p);p+=2;n-=2;
 if(!akm || akm>n/4)return 0;
 for(unsigned i=0;i<akm;i++,p+=4,n-=4)if(suite(p,2))a->psk=1;
 if(n){if(n<2)return 0;p+=2;n-=2;}
 if(n){if(n<2)return 0;unsigned pmkid=le16(p);p+=2;n-=2;if(pmkid>n/16)return 0;p+=pmkid*16;n-=pmkid*16;}
 if(n && n!=4)return 0;
 a->rsn=1;return 1;
}
int falcon_wifi_parse(const falcon_u8 *f,falcon_size n,falcon_i16 rssi,struct falcon_wifi_ap *out){
 if(!f || !out || n<36 || n>4096)return 0;
 unsigned fc=le16(f);
 if((fc&0x00ff)!=0x80 && (fc&0x00ff)!=0x50)return 0;
 if(fc&0x4300)return 0;
 struct falcon_wifi_ap a={0};
 for(unsigned i=0;i<6;i++)a.bssid[i]=f[16+i];
 if(a.bssid[0]&1)return 0;
 falcon_u8 any=0;for(unsigned i=0;i<6;i++)any|=a.bssid[i];if(!any)return 0;
 a.privacy=(le16(f+34)&0x10)!=0;a.rssi_dbm=rssi;
 falcon_size i=36;int ssid_seen=0,rsn_seen=0,channel_seen=0;
 while(i<n){
  if(n-i<2)return 0;
  unsigned tag=f[i++],len=f[i++];if(len>n-i)return 0;
  if(tag==0){if(ssid_seen++ || len>32)return 0;a.ssid_len=(falcon_u8)len;for(unsigned j=0;j<len;j++)a.ssid[j]=f[i+j];}
  else if(tag==3){if(channel_seen++ || len!=1 || !f[i])return 0;a.channel=f[i];}
  else if(tag==48){if(rsn_seen++ || !parse_rsn(f+i,len,&a))return 0;}
  i+=len;
 }
 if(!ssid_seen)return 0;
 *out=a;return 1;
}
int falcon_wifi_scan_add(struct falcon_wifi_scan *s,const falcon_u8 *frame,falcon_size n,falcon_i16 rssi){
 if(!s || s->count>FALCON_WIFI_SCAN_MAX)return 0;
 struct falcon_wifi_ap a;
 if(!falcon_wifi_parse(frame,n,rssi,&a))return 0;
 for(falcon_size i=0;i<s->count;i++)if(bytes_eq(s->entries[i].bssid,a.bssid,6)){
  if(!a.ssid_len && s->entries[i].ssid_len){a.ssid_len=s->entries[i].ssid_len;for(unsigned j=0;j<a.ssid_len;j++)a.ssid[j]=s->entries[i].ssid[j];}
  s->entries[i]=a;return 1;
 }
 if(s->count==FALCON_WIFI_SCAN_MAX)return 0;
 s->entries[s->count++]=a;return 1;
}
