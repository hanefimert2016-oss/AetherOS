#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../drivers/falcon_dmar.h"
static void put32(fd_u8*p,fd_u32 v){for(unsigned i=0;i<4;i++)p[i]=(fd_u8)(v>>(i*8));}
static void checksum(fd_u8*t,unsigned n){t[9]=0;unsigned s=0;for(unsigned i=0;i<n;i++)s+=t[i];t[9]=(fd_u8)(0u-s);}
static fd_u32 mode;
static int read_status(void*ctx,fd_u64 addr,fd_u32*out){
 (void)ctx;
 if(addr==0xfed90000ULL||addr==0xfed91000ULL){*out=0x10;return 1;}
 if(addr==0xfed9001cULL||addr==0xfed9101cULL){
  *out=mode==2?0xffffffffu:mode==1&&addr==0xfed9101cULL?0x80000000u:0;
  return 1;
 }
 return 0;
}
int main(void){
 fd_u8 t[80]={0};
 memcpy(t,"DMAR",4);put32(t+4,sizeof t);t[36]=38;
 t[50]=16;put32(t+56,0xfed90000u);
 t[66]=16;put32(t+72,0xfed91000u);
 checksum(t,sizeof t);
 fd_u64 units[FALCON_DMAR_MAX]={0};fd_u32 n=0;
 assert(falcon_dmar_parse(t,sizeof t,units,&n)&&n==2);
 assert(units[0]==0xfed90000ULL&&units[1]==0xfed91000ULL);
 assert(falcon_dmar_status(units,n,read_status,0)==FDM_INACTIVE);
 mode=1;assert(falcon_dmar_status(units,n,read_status,0)==FDM_ACTIVE);
 mode=2;assert(falcon_dmar_status(units,n,read_status,0)==FDM_UNKNOWN);
 t[50]=0;checksum(t,sizeof t);assert(!falcon_dmar_parse(t,sizeof t,units,&n));
 t[50]=16;put32(t+72,0xfed90000u);checksum(t,sizeof t);
 assert(!falcon_dmar_parse(t,sizeof t,units,&n));
 put32(t+72,0xfed91001u);checksum(t,sizeof t);
 assert(!falcon_dmar_parse(t,sizeof t,units,&n));
 puts("PASS: DMAR parser and read-only VT-d active/inactive/unknown gate");
 return 0;
}
