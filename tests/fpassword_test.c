#include "fpassword.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
i32 k_strlen(const char*s){return (i32)strlen(s);}
i32 k_strcmp(const char*a,const char*b){return strcmp(a,b);}
void k_memcpy(void*a,const void*b,u32 n){memcpy(a,b,n);}
void k_memset(void*a,u8 c,u32 n){memset(a,c,n);}
volatile u32 g_ticks;
u64 rdtsc(void){return 1234;}
int main(void){
 fp_contents v={0},r;u8 key[48],k[48],salt[16]={0},s[16],nonce[12]={0};char out[FP_TEXT],other[FP_TEXT],host[64];
 assert(fp_host("Example.COM",host)&&!strcmp(host,"example.com"));
 assert(!fp_host("https://example.com",host)&&!fp_host("example.com/path",host));
 strcpy(v.entry[0].host,"example.com");strcpy(v.entry[0].login,"alice");strcpy(v.entry[0].secret,"fake-test-secret");
 assert(fp_key("test-only-master-phrase",salt,key));assert(!fp_key("short",salt,k));
 assert(fp_seal(&v,key,salt,nonce,out));assert(!strstr(out,"fake-test-secret"));
 nonce[0]=1;assert(fp_seal(&v,key,salt,nonce,other)&&strcmp(out,other));
 assert(fp_open(out,strlen(out),"test-only-master-phrase",&r,k,s)&&!memcmp(&v,&r,sizeof v)&&!memcmp(k,key,48));
 assert(!fp_open(out,strlen(out),"incorrect-passphrase",&r,k,s));
 out[111]=out[111]=='0'?'1':'0';assert(!fp_open(out,strlen(out),"test-only-master-phrase",&r,k,s));
 for(u32 i=0;i<sizeof r;i++)assert(!((u8*)&r)[i]);
 assert(!fp_open(other,strlen(other)-1,"test-only-master-phrase",&r,k,s));
 fp_wipe(&v,sizeof v);fp_wipe(key,sizeof key);puts("PASS Fpassword authenticated encryption, roundtrip, nonce variation, wrong passphrase, tamper and truncated vault rejection");return 0;
}
