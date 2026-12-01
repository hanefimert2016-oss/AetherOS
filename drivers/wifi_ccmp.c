/* IEEE 802.11 CCMP-128 infrastructure data path, RFC 3610 CCM. */
#include "wifi_ccmp.h"
#include "wifi_aes.h"
#include "wpa2_psk.h"
typedef falcon_u8 u8;typedef falcon_size sz;typedef falcon_u64 u64;
#define PN_MAX 0xffffffffffffull
static void cp(u8*d,const u8*s,sz n){while(n--)*d++=*s++;}
int falcon_ccmp_key_init(struct falcon_ccmp_key*k,const u8 tk[16],unsigned id,u64 rx){if(!k||!tk||id>3||rx>PN_MAX)return 0;falcon_wifi_secret_clear(k,sizeof *k);cp(k->key,tk,16);k->id=(u8)id;for(unsigned i=0;i<17;i++)k->rx_pn[i]=rx;k->valid=1;return 1;}
static sz header(const u8*f,sz n,unsigned*tid){if(n<24||(f[0]&15)!=8||(f[1]&3)==3||(f[1]&0x84)||(f[22]&15))return 0;if((f[0]&0xf0)!=0&&(f[0]&0xf0)!=0x80)return 0;if(f[0]&0x80){if(n<26||(f[24]&0x80))return 0;*tid=f[24]&15;return 26;}*tid=16;return 24;}
static void context(const u8*f,unsigned tid,u64 pn,u8 nonce[13],u8 aad[24]){nonce[0]=(u8)(tid==16?0:tid);cp(nonce+1,f+10,6);for(unsigned i=0;i<6;i++)nonce[12-i]=(u8)(pn>>(8*i));aad[0]=f[0]&0x8f;aad[1]=(f[1]|0x40)&0xc7;cp(aad+2,f+4,18);aad[20]=f[22]&15;aad[21]=0;aad[22]=(u8)(tid==16?0:tid);aad[23]=0;}
static void pn_write(u8*p,u64 pn,unsigned id){p[0]=(u8)pn;p[1]=(u8)(pn>>8);p[2]=0;p[3]=(u8)(0x20|(id<<6));for(unsigned i=2;i<6;i++)p[i+2]=(u8)(pn>>(8*i));}
static u64 pn_read(const u8*p){u64 r=(u64)p[0]|((u64)p[1]<<8);for(unsigned i=2;i<6;i++)r|=(u64)p[i+2]<<(8*i);return r;}
static int separate(const u8*a,sz an,const u8*b,sz bn){__UINTPTR_TYPE__ x=(__UINTPTR_TYPE__)a,y=(__UINTPTR_TYPE__)b;return x<=y?an<=y-x:bn<=x-y;}
sz falcon_ccmp_protect(struct falcon_ccmp_key*k,const u8*f,sz n,u8*out,sz cap){if(!k||!k->valid||!f||!out||n>4096||cap<n+16||!separate(f,n,out,n+16)||k->tx_pn>=PN_MAX)return 0;unsigned tid;sz h=header(f,n,&tid);if(!h||n==h||(f[1]&0x40))return 0;u64 pn=++k->tx_pn;u8 nonce[13],aad[24];cp(out,f,h);out[1]|=0x40;pn_write(out+h,pn,k->id);context(out,tid,pn,nonce,aad);if(!falcon_ccm_encrypt(k->key,nonce,aad,tid==16?22:24,f+h,n-h,out+h+8,out+n+8))return 0;return n+16;}
sz falcon_ccmp_unprotect(struct falcon_ccmp_key*k,const u8*f,sz n,u8*out,sz cap){if(!k||!k->valid||!f||!out||n<40||n>4112||cap<n-16||!separate(f,n,out,n-16))return 0;unsigned tid;sz h=header(f,n,&tid);if(!h||n<=h+16||!(f[1]&0x40))return 0;const u8*p=f+h;if(p[2]||p[3]!=(0x20u|(k->id<<6)))return 0;u64 pn=pn_read(p);if(pn<=k->rx_pn[tid])return 0;u8 nonce[13],aad[24];context(f,tid,pn,nonce,aad);if(!falcon_ccm_decrypt(k->key,nonce,aad,tid==16?22:24,p+8,n-h-16,f+n-8,out+h))return 0;cp(out,f,h);out[1]&=(u8)~0x40;k->rx_pn[tid]=pn;return n-16;}
