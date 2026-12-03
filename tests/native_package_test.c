#include "falcon.h"
#include "shfs.h"
#include "download_name.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>
settings_t SET;volatile u32 g_ticks;
bool net_connected(void){return true;} /* mock transport has a working route */
u64 rdtsc(void){return 1234;}
u8 inb(u16 p){(void)p;return 0x20;}
void outb(u16 p,u8 v){(void)p;(void)v;}
i32 k_strlen(const char*s){return (i32)strlen(s);}
i32 k_strcmp(const char*a,const char*b){return strcmp(a,b);}
i32 k_strncmp(const char*a,const char*b,i32 n){return strncmp(a,b,n);}
char*k_strcpy(char*a,const char*b){return strcpy(a,b);}
char*k_strcat(char*a,const char*b){return strcat(a,b);}
void k_memcpy(void*a,const void*b,u32 n){memcpy(a,b,n);}
void k_memset(void*a,u8 c,u32 n){memset(a,c,n);}
void k_itoa(u32 v,char*b,i32 base){(void)base;sprintf(b,"%u",v);}
bool market_disk_save(const char*id,const char*p,u32 n){(void)id;(void)p;(void)n;return false;}
void market_disk_restore(void){}
bool market_disk_delete(const char*id){(void)id;return false;}
static const char package[]="FAPP/1\nid=browser-test\nname=Browser Test\nversion=1.0.0\nsummary=Review package\n\necho actual app\n";
static char body[512];static u32 response_bytes;
bool native_https_get(const char*host,const char*path,char*out,u32 cap){
    assert(!strcmp(host,"raw.githubusercontent.com"));
    const char*data=strstr(path,"catalog.fcat")?body:package;
    i32 n=snprintf(out,cap,"HTTP/1.1 200 OK\r\nContent-Length: %zu\r\n\r\n%s",strlen(data),data);
    if(n<0||(u32)n>=cap)return false;response_bytes=(u32)n;return true;
}
u32 native_https_response_size(void){return response_bytes;}
static u32 review_calls;
const char*native_https_status(void){return "Mock rejection";}
bool native_https_submit_review(const char*token,const char*json,u32 bytes,char*r,u32 cap){
    assert(!strcmp(token,"fp_0123456789abcdef0123456789abcdef"));
    assert(bytes==strlen(json)&&!strstr(json,token)&&strstr(json,"FALCON-FAPP-REVIEW/1\\nsha256="));
    assert(strstr(json,"package_base64=RkFQUC8xCmlkP"));
    review_calls++;if(cap)r[0]=0;return true;
}
int main(void){
    u8 hash[32];char hex[65],bad[sizeof package],path[SHFS_PATH],second[SHFS_PATH];
    sha256_hash((const u8*)package,strlen(package),hash);hex_encode(hash,32,hex);
    snprintf(body,sizeof body,"FCAT/1\nCAT|browser-test|1.0.0|Browser Test|%s|browser-test-v1.0.0.app.pkg\n",hex);
    SET.active_user=SET.default_user=0;shfs_init();market_init();market_refresh();
    assert(market_catalog_fresh()&&market_count()==1&&!market_installed(0));
    strcpy(bad,package);char*p=strstr(bad,"actual app");*p='x';
    assert(market_install_local(bad,strlen(bad))<0&&!market_installed(0));
    SET.active_user=1;assert(market_install_local(package,strlen(package))<0);
    SET.active_user=0;assert(market_install_local(package,strlen(package))==0&&market_installed_verified(0));
    assert(market_install_local(bad,strlen(bad))<0);
    shfs_ent_t*file=shfs_lookup("/home/falcon/apps/browser-test.pkg");
    assert(file);p=strstr(file->data,"actual app");*p='x';assert(market_installed(0)&&market_has_update(0)&&!market_installed_verified(0));
    market_download(0);assert(market_installed_verified(0)&&!market_has_update(0));
    SET.active_user=1;market_uninstall(0);assert(market_installed(0));
    SET.active_user=0;market_uninstall(0);assert(!market_installed(0));
    assert(download_path_for_url("/x/hello.app.pkg?download=1",true,path)&&!strcmp(path,"/home/falcon/Downloads/hello.app.pkg"));
    assert(!download_path_for_url("/x/%2e%2e",false,path));
    assert(download_path_for_url("/x/extraordinarily-long-package-name-111111111.app.pkg",true,path));
    assert(download_path_for_url("/x/extraordinarily-long-package-name-222222222.app.pkg",true,second));
    assert(strlen(path)==55&&strcmp(path,second)&&download_is_fapp_url(path));
    char argv[8][64]={{0}};strcpy(argv[0],"update");strcpy(argv[1],"install");assert(!fapp_argv_allowed(2,argv));
    strcpy(argv[1],"status");assert(fapp_argv_allowed(2,argv));strcpy(argv[0],"ls");assert(!fapp_argv_allowed(2,argv));
    const char validui[]="#ui:title=App\n#ui:button=About|uname\n";
    const char badui[]="#ui:button=Unsafe|update install; echo blocked\n";
    const char unknownui[]="#ui:unknown=foo\n";
    const char duplicateui[]="#ui:title=A\n#ui:title=B\n";
    assert(fapp_ui_validate(validui,sizeof validui-1));
    assert(!fapp_ui_validate(badui,sizeof badui-1)&&!fapp_ui_validate(unknownui,sizeof unknownui-1)&&!fapp_ui_validate(duplicateui,sizeof duplicateui-1));
    assert(!market_review_submit(package,strlen(package),"bad\r\nInjected: value")&&review_calls==0);
    assert(!market_review_submit(package,strlen(package),"github_pat_fixture_only_not_a_real_token")&&review_calls==0);
    assert(!market_review_submit("not a package",13,"fp_0123456789abcdef0123456789abcdef")&&review_calls==0);
    assert(market_review_submit(package,strlen(package),"fp_0123456789abcdef0123456789abcdef")&&review_calls==1);
    assert(strstr(market_review_status(),"awaiting approval"));
    puts("PASS native review request construction and secret exclusion (mock transport; no public issue created)");
    puts("PASS native catalog local install, real SHA-256 tamper rejection, owner policy, repair and long filenames");
    return 0;
}
