#include "update_manifest.h"
#include <string.h>
#include <assert.h>
#include <stdio.h>
i32 k_strlen(const char*s){return (i32)strlen(s);}
i32 k_strcmp(const char*a,const char*b){return strcmp(a,b);}
i32 k_strncmp(const char*a,const char*b,i32 n){return strncmp(a,b,n);}
char*k_strcpy(char*a,const char*b){return strcpy(a,b);}
char*k_strcat(char*a,const char*b){return strcat(a,b);}
#define GOOD "FOSUP/1\nversion=2.0.43-beta\ntag=os-v2.0.43-beta\nasset=FalconOS-2.0.43-beta.iso\nsha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\nbytes=33554432\n"
int main(void){
    fos_manifest m;char text[256]=GOOD;u32 n=(u32)strlen(text);
    assert(fos_parse(text,n,1,&m)&&m.bytes==33554432u&&!strcmp(m.version,"2.0.43-beta"));
    assert(!fos_parse(text,n,0,&m)&&!fos_parse(text,n,2,&m)&&!fos_parse(text,n-1,1,&m));
    char *p=strstr(text,"os-v");*p='x';assert(!fos_parse(text,n,1,&m));*p='o';
    p=strstr(text,"0123456789");*p='z';assert(!fos_parse(text,n,1,&m));*p='0';
    p=strstr(text,"33554432");memcpy(p,"99999999",8);assert(fos_parse(text,n,1,&m));memcpy(p,"00000000",8);assert(!fos_parse(text,n,1,&m));
    strcpy(text,GOOD);strcat(text,"unknown=1\n");assert(!fos_parse(text,(u32)strlen(text),1,&m));
    puts("PASS FOSUP strict fields, channel, size, tag, digest and trailing data validation");return 0;
}
