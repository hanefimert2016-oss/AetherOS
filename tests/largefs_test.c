#include "largefs.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define COUNT 147456u
static u8 disk[COUNT*512u];static i32 fail=-1;
settings_t SET;volatile u32 g_ticks;
u64 rdtsc(void){return 1234;}
void k_memcpy(void*a,const void*b,u32 n){memcpy(a,b,n);}
void k_memset(void*a,u8 c,u32 n){memset(a,c,n);}
char*k_strcpy(char*a,const char*b){return strcpy(a,b);}
i32 k_strcmp(const char*a,const char*b){return strcmp(a,b);}
u32 diskdb_store_capacity(void){return SET.install_disk<0?0:LFS_START+COUNT;}
bool diskdb_store_io(u32 s,u8*p,u32 n,bool w){
    if(s<LFS_START||s-LFS_START+n>COUNT||!n||n>10||SET.install_disk<0)return false;
    if(w){if(fail==0)return false;if(fail>0)fail--;memcpy(disk+(s-LFS_START)*512u,p,n*512u);}
    else memcpy(p,disk+(s-LFS_START)*512u,n*512u);return true;
}
static u8 part[5120],check[5000];
int main(void){
    SET.install_disk=-1;assert(!lfs_mount());SET.install_disk=0;assert(lfs_mount()&&lfs_ready());
    const char*name="/home/falcon/Downloads/one.bin";u32 n=64u*1024u*1024u+23u;
    for(u32 j=0;j<sizeof part;j++)part[j]=(u8)(j*19u+5u);
    assert(lfs_begin(name,n));
    for(u32 at=0;at<n;){u32 k=n-at;if(k>sizeof part)k=sizeof part;assert(lfs_append(part,k));at+=k;}
    assert(lfs_finish()&&lfs_exists(name)&&lfs_verify(name));
    assert(lfs_mount()&&lfs_exists(name)&&lfs_verify(name));
    assert(lfs_read_at(name,5117,check,5000)==5000);
    for(u32 i=0;i<5000;i++)assert(check[i]==part[(5117u+i)%5120u]);
    assert(!lfs_begin(name,12));assert(!lfs_begin("/home/falcon/Downloads/../bad",12));
    const char*bad="/home/falcon/Downloads/partial.bin";assert(lfs_begin(bad,65536));assert(lfs_append(part,23));lfs_abort();
    assert(lfs_mount()&&!lfs_exists(bad)&&lfs_exists(name)&&lfs_retry_bytes()==65536);
    u64 before=lfs_free_bytes();assert(lfs_begin(bad,65536));
    assert(lfs_append(part,23));lfs_abort();assert(lfs_free_bytes()==before&&lfs_retry_bytes()==65536);
    assert(lfs_mount()&&lfs_free_bytes()==before&&lfs_retry_bytes()==65536);
    assert(lfs_begin(bad,65536));for(u32 i=0;i<65536;){u32 k=65536-i;if(k>sizeof part)k=sizeof part;assert(lfs_append(part,k));i+=k;}
    assert(lfs_finish()&&lfs_verify(bad)&&lfs_free_bytes()==before&&lfs_retry_bytes()==0);
    const char*next="/home/falcon/Downloads/next.bin";assert(lfs_begin(next,17)&&lfs_append(part,17)&&lfs_finish());
    assert(lfs_mount()&&lfs_exists(next)&&lfs_exists(bad)&&lfs_verify(bad)&&lfs_verify(next));
    const char*interrupted="/home/falcon/Downloads/writefail.bin";assert(lfs_begin(interrupted,65536));
    fail=0;assert(!lfs_append(part,sizeof part));fail=-1;assert(!lfs_exists(interrupted));
    before=lfs_free_bytes();assert(lfs_mount()&&lfs_retry_bytes()==65536);assert(lfs_begin(interrupted,65536));lfs_abort();assert(lfs_free_bytes()==before);
    disk[512u+31]^=1;assert(!lfs_verify(name));
    assert(!lfs_begin("/home/falcon/Downloads/too-big.bin",LFS_MAX_BYTES));
    puts("PASS LFS1 64 MiB+ stream, SHA-256, unaligned reads, remount, exact-extent retry, write failure and capacity bounds");return 0;
}
