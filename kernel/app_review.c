/* Direct native device-to-GitHub review submission. The fine-grained token
 * belongs to the user, stays in RAM and is never embedded in a package.
 * A review issue is public source, NOT a published catalog release. */
#include "falcon.h"
static const char*status="No review submitted";
const char*market_review_status(void){return status;}
bool falcon_review_token_valid(const char*t){
    if(!t)return false;
    u32 n=0;while(n<256&&t[n]){
        char c=t[n];if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'))return false;n++;
    }
    return n>=20&&n<256&&k_strncmp(t,"github_pat_",11)==0;
}
static void wipe(void*p,u32 n){volatile u8*q=p;while(n--)*q++=0;}
bool market_review_submit(const char*pkg,u32 bytes,const char*token){
    static char json[8192],response[32768];
    if(!pkg||bytes<70||bytes>4095||!market_validate_app_pkg(pkg,bytes)){status="Publish: invalid FAPP/1 package";return false;}
    if(!falcon_review_token_valid(token)){status="Publish: fine-grained github_pat_ token required";return false;}
    if(!net_connected()){status="Publish: connect to the internet first";return false;}
    char id[33],digest_hex[65];u8 digest[32];u32 n=0;
    for(const char*p=pkg+10;*p&&*p!='\n'&&n<32;p++)id[n++]=*p;id[n]=0;
    sha256_hash((const u8*)pkg,bytes,digest);hex_encode(digest,32,digest_hex);
    k_strcpy(json,"{\"title\":\"FalconOS FAPP review: ");k_strcat(json,id);
    k_strcat(json,"\",\"body\":\"FALCON-FAPP-REVIEW/1\\nsha256=");k_strcat(json,digest_hex);
    k_strcat(json,"\\npackage_base64=");
    u32 at=(u32)k_strlen(json);
    static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for(u32 i=0;i<bytes;i+=3){
        u32 value=(u32)(u8)pkg[i]<<16;
        if(i+1<bytes)value|=(u32)(u8)pkg[i+1]<<8;
        if(i+2<bytes)value|=(u8)pkg[i+2];
        if(at+9>=sizeof json){wipe(json,sizeof json);status="Publish: submission too large";return false;}
        json[at++]=alphabet[(value>>18)&63];json[at++]=alphabet[(value>>12)&63];
        json[at++]=i+1<bytes?alphabet[(value>>6)&63]:'=';
        json[at++]=i+2<bytes?alphabet[value&63]:'=';
    }
    json[at++]='\\';json[at++]='n';json[at++]='"';json[at++]='}';json[at]=0;
    bool ok=native_https_submit_review(token,json,at,response,sizeof response);
    status=ok?"Review created on GitHub; awaiting approval":native_https_status();
    wipe(json,sizeof json);wipe(response,sizeof response);wipe(digest,sizeof digest);
    return ok;
}
