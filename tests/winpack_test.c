#include "winpack.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
volatile u32 g_ticks;
u64 rdtsc(void){return 1234;}
void k_memcpy(void*a,const void*b,u32 n){memcpy(a,b,n);}
void k_memset(void*a,u8 c,u32 n){memset(a,c,n);}
char*k_strcpy(char*a,const char*b){return strcpy(a,b);}
typedef struct{u8 data[4096];u32 size;} memory;
static i32 rd(void*c,u32 off,u8*p,u32 n){memory*m=c;if(off>m->size||n>m->size-off)return -1;memcpy(p,m->data+off,n);return(i32)n;}
static bool wr(void*c,const u8*p,u32 n){memory*m=c;if(n>sizeof m->data-m->size)return false;memcpy(m->data+m->size,p,n);m->size+=n;return true;}
static void w16(u8*p,u16 n){p[0]=(u8)n;p[1]=(u8)(n>>8);}
static void w32(u8*p,u32 n){for(u32 i=0;i<4;i++)p[i]=(u8)(n>>(8*i));}
int main(void){
    static memory exe,pkg;exe.size=1024;u8*p=exe.data;p[0]='M';p[1]='Z';w32(p+60,64);w32(p+64,0x4550);w16(p+68,0x8664);w16(p+70,1);w16(p+84,112);w16(p+86,2);
    u8*op=p+88;w16(op,0x20b);w32(op+16,0x1000);w32(op+56,0x2000);w32(op+60,512);w16(op+68,3);
    u8*s=op+112;w32(s+8,512);w32(s+12,0x1000);w32(s+16,512);w32(s+20,512);w32(s+36,0x60000020);
    for(u32 i=512;i<1024;i++)p[i]=(u8)i;
    pe_info_t info;assert(winpack_pe(rd,&exe,exe.size,&info)&&info.x64&&info.sections==1);
    assert(winpack_create(rd,&exe,exe.size,"hello.exe",wr,&pkg));assert(pkg.size==exe.size+160);
    assert(!memcmp(pkg.data+128,exe.data,exe.size));assert(winpack_verify(rd,&pkg,pkg.size,&info));
    pkg.data[700]^=1;assert(!winpack_verify(rd,&pkg,pkg.size,&info));pkg.data[700]^=1;
    w32(s+20,900);assert(!winpack_pe(rd,&exe,exe.size,&info));
    puts("PASS FEXE/1 PE validation, byte-exact package, SHA-256 and corrupted PE rejection");return 0;
}
