#include "fpassword.h"
#include "../drivers/wifi_aes.h"
void fp_wipe(void*p,u32 n){volatile u8*q=p;while(n--)*q++=0;}
static bool same(const u8*a,const u8*b,u32 n){u8 diff=0;for(u32 i=0;i<n;i++)diff|=a[i]^b[i];return diff==0;}
static bool field_ok(const char*p){for(u32 i=0;i<FP_FIELD;i++){u8 c=p[i];if(!c)return true;if(c<32||c>126)return false;}return false;}
bool fp_host(const char*p,char out[FP_FIELD]){
 if(!p||!out)return false;u32 n=0;bool dot=false;
 for(;p[n];n++){char c=p[n];if(n>=FP_FIELD-1)return false;if(c>='A'&&c<='Z')c+=32;
  if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='.'))return false;
  if(c=='.'){if(!n||out[n-1]=='.'||out[n-1]=='-')return false;dot=true;}
  if(c=='-'&&(!n||out[n-1]=='.'))return false;out[n]=c;
 }
 if(!n||!dot||out[n-1]=='.'||out[n-1]=='-')return false;out[n]=0;return true;
}
static bool valid(const fp_contents*c){
 for(u32 i=0;i<FP_ENTRIES;i++){const fp_entry*e=&c->entry[i];char canonical[FP_FIELD];
  if(!field_ok(e->host)||!field_ok(e->login)||!field_ok(e->secret))return false;
  if(!e->host[0]){if(e->login[0]||e->secret[0])return false;continue;}
  if(!fp_host(e->host,canonical)||k_strcmp(canonical,e->host)||!e->login[0]||!e->secret[0])return false;
 }
 return true;
}
bool fp_entropy(u8*out,u32 n){
 if(!out||!n)return false;
 u32 a=1,b,c,d;__asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d));
 if(!(c&(1u<<30)))return false; /* no timestamp/weak RNG fallback */
 for(u32 at=0;at<n;){u64 v=0;u8 ok=0;
  for(u32 i=0;i<32&&!ok;i++)__asm__ volatile("rdrand %0; setc %1":"=r"(v),"=qm"(ok));
  if(!ok){fp_wipe(out,n);return false;}
  for(u32 j=0;j<8&&at<n;j++,at++)out[at]=(u8)(v>>(j*8));
  fp_wipe(&v,sizeof v);
 }return true;
}
bool fp_key(const char*pass,const u8 salt[16],u8 key[48]){
 if(!pass||!salt||!key)return false;
 u32 n=0;while(n<64&&pass[n])n++;
 if(n<12||n>=64)return false;
 pbkdf2_sha256((const u8*)pass,n,salt,16,FP_ROUNDS,key,48);return true;
}
static void crypt(const u8 key[48],const u8 nonce[12],const u8*in,u8*out){
 struct falcon_aes128 aes;u8 block[16],stream[16];falcon_aes128_init(&aes,key);k_memcpy(block,nonce,12);
 for(u32 at=0;at<FP_PAYLOAD;at+=16){u32 i=at/16;
  block[12]=(u8)(i>>24);block[13]=(u8)(i>>16);block[14]=(u8)(i>>8);block[15]=(u8)i;
  falcon_aes128_encrypt(&aes,block,stream);
  for(u32 j=0;j<16;j++)out[at+j]=in[at+j]^stream[j];
 }fp_wipe(&aes,sizeof aes);fp_wipe(block,16);fp_wipe(stream,16);
}
bool fp_seal(const fp_contents*c,const u8 key[48],const u8 salt[16],const u8 nonce[12],char text[FP_TEXT]){
 if(!c||!key||!salt||!nonce||!text||!valid(c))return false;
 u8 b[FP_BINARY];k_memcpy(b,"FPV1",4);k_memcpy(b+4,salt,16);k_memcpy(b+20,nonce,12);
 crypt(key,nonce,(const u8*)c,b+32);hmac_sha256(key+16,32,b,FP_BINARY-32,b+FP_BINARY-32);
 hex_encode(b,sizeof b,text);fp_wipe(b,sizeof b);return true;
}
static int digit(char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;}
bool fp_open(const char*text,u32 n,const char*pass,fp_contents*out,u8 key[48],u8 salt[16]){
 if(!out||!key||!salt)return false;
 fp_wipe(out,sizeof *out);fp_wipe(key,48);fp_wipe(salt,16);
 if(!text||n!=FP_TEXT-1)return false;
 u8 b[FP_BINARY],tag[32];bool ok=false;
 for(u32 i=0;i<sizeof b;i++){int h=digit(text[2*i]),l=digit(text[2*i+1]);if(h<0||l<0)goto done;b[i]=(u8)(h*16+l);}
 if(!same(b,(const u8*)"FPV1",4)||!fp_key(pass,b+4,key))goto done;
 hmac_sha256(key+16,32,b,FP_BINARY-32,tag);
 if(!same(tag,b+FP_BINARY-32,32))goto done;
 crypt(key,b+20,b+32,(u8*)out);if(!valid(out))goto done;
 k_memcpy(salt,b+4,16);ok=true;
done:
 fp_wipe(b,sizeof b);fp_wipe(tag,sizeof tag);
 if(!ok){fp_wipe(out,sizeof *out);fp_wipe(key,48);fp_wipe(salt,16);}return ok;
}
