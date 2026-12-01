/* Original FalconOS: FIPS 180-4, RFC 2104, RFC 8018, IEEE 802.11. */
#include "wpa2_psk.h"
typedef falcon_u8 u8;typedef falcon_u32 u32;typedef falcon_u64 u64;typedef falcon_size sz;
struct sha1 { u32 h[5]; u64 bytes; u8 block[64]; sz used; };
static void copy(u8 *d,const u8 *s,sz n){while(n--)*d++=*s++;}
void falcon_wifi_secret_clear(void *p,sz n){volatile u8 *v=(volatile u8*)p;while(n--)*v++=0;}
static u32 rol(u32 v,unsigned n){return (v<<n)|(v>>(32-n));}
static u32 be32(const u8 *p){return ((u32)p[0]<<24)|((u32)p[1]<<16)|((u32)p[2]<<8)|p[3];}
static unsigned be16(const u8 *p){return ((unsigned)p[0]<<8)|p[1];}
static void put32(u8 *p,u32 v){p[0]=(u8)(v>>24);p[1]=(u8)(v>>16);p[2]=(u8)(v>>8);p[3]=(u8)v;}
static void compress(struct sha1 *s,const u8 *b){
 u32 w[80],a=s->h[0],c=s->h[2],d=s->h[3],e=s->h[4],z=s->h[1];
 for(unsigned i=0;i<16;i++)w[i]=be32(b+4*i);
 for(unsigned i=16;i<80;i++)w[i]=rol(w[i-3]^w[i-8]^w[i-14]^w[i-16],1);
 for(unsigned i=0;i<80;i++){u32 f,k;
 if(i<20){f=(z&c)|(~z&d);k=0x5a827999u;}
 else if(i<40){f=z^c^d;k=0x6ed9eba1u;}
 else if(i<60){f=(z&c)|(z&d)|(c&d);k=0x8f1bbcdcu;}
 else{f=z^c^d;k=0xca62c1d6u;}
 u32 t=rol(a,5)+f+e+k+w[i];e=d;d=c;c=rol(z,30);z=a;a=t;}
 s->h[0]+=a;s->h[1]+=z;s->h[2]+=c;s->h[3]+=d;s->h[4]+=e;
 falcon_wifi_secret_clear(w,sizeof w);
}
static void init(struct sha1 *s){s->h[0]=0x67452301u;s->h[1]=0xefcdab89u;s->h[2]=0x98badcfeu;s->h[3]=0x10325476u;s->h[4]=0xc3d2e1f0u;s->bytes=0;s->used=0;}
static void feed(struct sha1 *s,const u8 *p,sz n){s->bytes+=n;while(n){sz take=64-s->used;if(take>n)take=n;copy(s->block+s->used,p,take);s->used+=take;p+=take;n-=take;if(s->used==64){compress(s,s->block);s->used=0;}}}
static void finish(struct sha1 *s,u8 out[20]){
 u64 bits=s->bytes*8;u8 pad[128]={0x80};sz n=s->used<56?56-s->used:120-s->used;
 for(unsigned i=0;i<8;i++)pad[n+7-i]=(u8)(bits>>(8*i));
 feed(s,pad,n+8);for(unsigned i=0;i<5;i++)put32(out+4*i,s->h[i]);falcon_wifi_secret_clear(s,sizeof *s);
}
struct hmac {struct sha1 in,out;};
static void hinit(struct hmac *h,const u8 *key,sz n){
 u8 b[64],digest[20];struct sha1 t;
 if(n>64){init(&t);feed(&t,key,n);finish(&t,digest);key=digest;n=20;}
 for(unsigned i=0;i<64;i++)b[i]=(u8)((i<n?key[i]:0)^0x36);
 init(&h->in);feed(&h->in,b,64);
 for(unsigned i=0;i<64;i++)b[i]=(u8)((i<n?key[i]:0)^0x5c);
 init(&h->out);feed(&h->out,b,64);
 falcon_wifi_secret_clear(b,sizeof b);falcon_wifi_secret_clear(digest,sizeof digest);
}
static void hfinish(struct hmac *h,u8 out[20]){u8 d[20];finish(&h->in,d);feed(&h->out,d,20);finish(&h->out,out);falcon_wifi_secret_clear(d,sizeof d);}
static void hrun(const struct hmac *base,const u8 *msg,sz n,u8 out[20]){struct hmac h=*base;feed(&h.in,msg,n);hfinish(&h,out);}
static int hex(u8 x){if(x>='0'&&x<='9')return x-'0';if(x>='a'&&x<='f')return x-'a'+10;if(x>='A'&&x<='F')return x-'A'+10;return -1;}
int falcon_wpa2_pmk(const u8 *pass,sz plen,const u8 *ssid,sz slen,u8 pmk[32]){
 if(!pass||!ssid||!pmk||!slen||slen>32||plen<8||plen>64)return 0;
 if(plen==64){u8 tmp[32];for(unsigned i=0;i<32;i++){int hi=hex(pass[2*i]),lo=hex(pass[2*i+1]);if(hi<0||lo<0){falcon_wifi_secret_clear(tmp,sizeof tmp);return 0;}tmp[i]=(u8)((hi<<4)|lo);}copy(pmk,tmp,32);falcon_wifi_secret_clear(tmp,sizeof tmp);return 1;}
 for(sz i=0;i<plen;i++)if(pass[i]<32||pass[i]>126)return 0;
 struct hmac h;hinit(&h,pass,plen);u8 salt[36],u[20],t[20];copy(salt,ssid,slen);
 for(unsigned block=1;block<=2;block++){put32(salt+slen,block);hrun(&h,salt,slen+4,u);copy(t,u,20);for(unsigned i=1;i<4096;i++){hrun(&h,u,20,u);for(unsigned j=0;j<20;j++)t[j]^=u[j];}copy(pmk+(block-1)*20,t,block==1?20:12);}
 falcon_wifi_secret_clear(&h,sizeof h);falcon_wifi_secret_clear(u,sizeof u);falcon_wifi_secret_clear(t,sizeof t);falcon_wifi_secret_clear(salt,sizeof salt);return 1;
}
static int less(const u8 *a,const u8 *b,sz n){for(sz i=0;i<n;i++)if(a[i]!=b[i])return a[i]<b[i];return 0;}
static void sorted(u8 *o,const u8 *a,const u8 *b,sz n){if(less(a,b,n)){copy(o,a,n);copy(o+n,b,n);}else{copy(o,b,n);copy(o+n,a,n);}}
int falcon_wpa2_ptk(const u8 pmk[32],const u8 aa[6],const u8 spa[6],const u8 anonce[32],const u8 snonce[32],u8 ptk[48]){
 if(!pmk||!aa||!spa||!anonce||!snonce||!ptk)return 0;
 static const u8 label[]="Pairwise key expansion";u8 data[sizeof label+76+1],d[20];
 copy(data,label,sizeof label);sorted(data+sizeof label,aa,spa,6);sorted(data+sizeof label+12,anonce,snonce,32);
 struct hmac h;hinit(&h,pmk,32);for(unsigned i=0;i<3;i++){data[sizeof data-1]=(u8)i;hrun(&h,data,sizeof data,d);copy(ptk+20*i,d,i==2?8:20);}
 falcon_wifi_secret_clear(&h,sizeof h);falcon_wifi_secret_clear(data,sizeof data);falcon_wifi_secret_clear(d,sizeof d);return 1;
}
#define MIC_OFF 81u
int falcon_wpa2_mic(const u8 kck[16],const u8 *frame,sz len,u8 mic[16]){
 if(!kck||!frame||!mic||len<99||len>65539||frame[0]<1||frame[0]>3||frame[1]!=3||be16(frame+2)!=len-4||frame[4]!=2||be16(frame+97)!=len-99)return 0;
 unsigned info=be16(frame+5);if((info&7)!=2||!(info&0x100))return 0;
 u8 zero[16]={0},d[20];struct hmac h;hinit(&h,kck,16);feed(&h.in,frame,MIC_OFF);feed(&h.in,zero,16);feed(&h.in,frame+MIC_OFF+16,len-MIC_OFF-16);hfinish(&h,d);copy(mic,d,16);falcon_wifi_secret_clear(d,sizeof d);return 1;
}
int falcon_wpa2_mic_verify(const u8 kck[16],const u8 *frame,sz len){u8 d[16];if(!falcon_wpa2_mic(kck,frame,len,d))return 0;unsigned diff=0;for(unsigned i=0;i<16;i++)diff|=d[i]^frame[MIC_OFF+i];falcon_wifi_secret_clear(d,sizeof d);return diff==0;}
