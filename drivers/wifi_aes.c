/* Original implementation from FIPS 197, RFC 3394 and RFC 3610.
 * Algebraic S-box; no secret-indexed lookup tables. Not independently audited. */
#include "wifi_aes.h"
#include "wpa2_psk.h"
typedef falcon_u8 u8; typedef falcon_size sz;
static void cp(u8*d,const u8*s,sz n){while(n--)*d++=*s++;}
static void zero(u8*d,sz n){while(n--)*d++=0;}
static u8 mul(u8 a,u8 b){u8 r=0;for(unsigned i=0;i<8;i++){r^=a&(u8)(0u-(b&1u));a=(u8)((a<<1)^(0x1bu&(0u-(a>>7))));b>>=1;}return r;}
static u8 rot(u8 a,unsigned n){return (u8)((a<<n)|(a>>(8-n)));}
static u8 inv(u8 a){u8 r=1;for(unsigned i=0;i<7;i++){a=mul(a,a);r=mul(r,a);}return r;}
static u8 sub(u8 a){u8 b=inv(a);return (u8)(b^rot(b,1)^rot(b,2)^rot(b,3)^rot(b,4)^0x63u);}
static u8 isub(u8 a){return inv((u8)(rot(a,1)^rot(a,3)^rot(a,6)^5u));}
void falcon_aes128_init(struct falcon_aes128*a,const u8 key[16]){cp(a->rk,key,16);u8 rc=1,t[4];for(unsigned i=16;i<176;i+=4){cp(t,a->rk+i-4,4);if(!(i%16)){u8 q=t[0];t[0]=sub(t[1])^rc;t[1]=sub(t[2]);t[2]=sub(t[3]);t[3]=sub(q);rc=mul(rc,2);}for(unsigned j=0;j<4;j++)a->rk[i+j]=a->rk[i-16+j]^t[j];}falcon_wifi_secret_clear(t,4);}
static void add(u8*s,const u8*k){for(unsigned i=0;i<16;i++)s[i]^=k[i];}
static void shift(u8*s,int back){u8 t[16];for(unsigned c=0;c<4;c++)for(unsigned r=0;r<4;r++)t[4*c+r]=s[4*((c+(back?4-r:r))%4)+r];cp(s,t,16);falcon_wifi_secret_clear(t,16);}
static void mix(u8*s,int back){for(unsigned c=0;c<4;c++){u8 *p=s+4*c,t[4];cp(t,p,4);for(unsigned j=0;j<4;j++){u8 a=t[j],b=t[(j+1)%4],d=t[(j+2)%4],e=t[(j+3)%4];p[j]=back?(u8)(mul(a,14)^mul(b,11)^mul(d,13)^mul(e,9)):(u8)(mul(a,2)^mul(b,3)^d^e);}falcon_wifi_secret_clear(t,4);}}
void falcon_aes128_encrypt(const struct falcon_aes128*a,const u8 in[16],u8 out[16]){u8 s[16];cp(s,in,16);add(s,a->rk);for(unsigned r=1;r<=10;r++){for(unsigned i=0;i<16;i++)s[i]=sub(s[i]);shift(s,0);if(r!=10)mix(s,0);add(s,a->rk+16*r);}cp(out,s,16);falcon_wifi_secret_clear(s,16);}
void falcon_aes128_decrypt(const struct falcon_aes128*a,const u8 in[16],u8 out[16]){u8 s[16];cp(s,in,16);add(s,a->rk+160);for(int r=9;r>=0;r--){shift(s,1);for(unsigned i=0;i<16;i++)s[i]=isub(s[i]);add(s,a->rk+16*r);if(r)mix(s,1);}cp(out,s,16);falcon_wifi_secret_clear(s,16);}
int falcon_aes_unwrap(const u8 key[16],const u8*in,sz n,u8*out,sz cap){if(!key||!in||!out||n<24||n>520||n%8||cap<n-8)return 0;struct falcon_aes128 a;falcon_aes128_init(&a,key);u8 acc[8],b[16];cp(acc,in,8);cp(out,in+8,n-8);unsigned blocks=(unsigned)(n/8-1);for(int j=5;j>=0;j--)for(unsigned i=blocks;i>0;i--){unsigned t=blocks*(unsigned)j+i;cp(b,acc,8);for(unsigned k=0;k<4;k++)b[7-k]^=(u8)(t>>(8*k));cp(b+8,out+8*(i-1),8);falcon_aes128_decrypt(&a,b,b);cp(acc,b,8);cp(out+8*(i-1),b+8,8);}unsigned diff=0;for(unsigned i=0;i<8;i++)diff|=acc[i]^0xa6u;if(diff)falcon_wifi_secret_clear(out,n-8);falcon_wifi_secret_clear(&a,sizeof a);falcon_wifi_secret_clear(acc,8);falcon_wifi_secret_clear(b,16);return diff==0;}
static void macblock(const struct falcon_aes128*a,u8 x[16],const u8 b[16]){for(unsigned i=0;i<16;i++)x[i]^=b[i];falcon_aes128_encrypt(a,x,x);}
static void macdata(const struct falcon_aes128*a,u8 x[16],const u8*p,sz n){u8 b[16];while(n){sz k=n<16?n:16;zero(b,16);cp(b,p,k);macblock(a,x,b);p+=k;n-=k;}falcon_wifi_secret_clear(b,16);}
static void auth(const struct falcon_aes128*a,const u8 nonce[13],const u8*ad,sz an,const u8*p,sz n,u8 x[16]){u8 b[16];zero(x,16);b[0]=(u8)(0x19|(an?0x40:0));cp(b+1,nonce,13);b[14]=(u8)(n>>8);b[15]=(u8)n;macblock(a,x,b);if(an){sz k=an<14?an:14;zero(b,16);b[0]=(u8)(an>>8);b[1]=(u8)an;cp(b+2,ad,k);macblock(a,x,b);macdata(a,x,ad+k,an-k);}macdata(a,x,p,n);falcon_wifi_secret_clear(b,16);}
static void ctr(const struct falcon_aes128*a,const u8 nonce[13],unsigned counter,u8 s[16]){s[0]=1;cp(s+1,nonce,13);s[14]=(u8)(counter>>8);s[15]=(u8)counter;falcon_aes128_encrypt(a,s,s);}
static void stream(const struct falcon_aes128*a,const u8 nonce[13],const u8*in,sz n,u8*out){u8 s[16];unsigned c=1;while(n){sz k=n<16?n:16;ctr(a,nonce,c++,s);for(sz i=0;i<k;i++)out[i]=in[i]^s[i];in+=k;out+=k;n-=k;}falcon_wifi_secret_clear(s,16);}
static int valid(const u8*k,const u8*nonce,const u8*ad,sz an,const u8*in,sz n,const u8*out,const u8*tag){return k&&nonce&&(!an||ad)&&an<0xff00u&&n<=65535u&&(!n||(in&&out))&&tag;}
int falcon_ccm_encrypt(const u8 k[16],const u8 nonce[13],const u8*ad,sz an,const u8*in,sz n,u8*out,u8 tag[8]){if(!valid(k,nonce,ad,an,in,n,out,tag))return 0;struct falcon_aes128 a;u8 x[16],s[16];falcon_aes128_init(&a,k);auth(&a,nonce,ad,an,in,n,x);ctr(&a,nonce,0,s);for(unsigned i=0;i<8;i++)tag[i]=x[i]^s[i];stream(&a,nonce,in,n,out);falcon_wifi_secret_clear(&a,sizeof a);falcon_wifi_secret_clear(x,16);falcon_wifi_secret_clear(s,16);return 1;}
int falcon_ccm_decrypt(const u8 k[16],const u8 nonce[13],const u8*ad,sz an,const u8*in,sz n,const u8 tag[8],u8*out){if(!valid(k,nonce,ad,an,in,n,out,tag))return 0;struct falcon_aes128 a;u8 x[16],s[16];falcon_aes128_init(&a,k);stream(&a,nonce,in,n,out);auth(&a,nonce,ad,an,out,n,x);ctr(&a,nonce,0,s);unsigned diff=0;for(unsigned i=0;i<8;i++)diff|=tag[i]^x[i]^s[i];if(diff)falcon_wifi_secret_clear(out,n);falcon_wifi_secret_clear(&a,sizeof a);falcon_wifi_secret_clear(x,16);falcon_wifi_secret_clear(s,16);return diff==0;}
