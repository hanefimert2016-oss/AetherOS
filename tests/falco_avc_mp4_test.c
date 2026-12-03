#include "mp4_mjpeg.h"
#include "../workers/falco_avc_aac_abi.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int falco_avc_decode(const favc_request*,const unsigned char*,favc_result*);
static fmp4_movie movie;
static u8 group[FAVC_INPUT];
static favc_result frame;
static bool read_at(void*ctx,u32 at,u8*p,u32 n){
 FILE*f=ctx;return !fseek(f,at,SEEK_SET)&&fread(p,1,n,f)==n;
}
int main(int argc,char**argv){
 assert(argc==2);FILE*f=fopen(argv[1],"rb");assert(f);assert(!fseek(f,0,SEEK_END));u32 bytes=(u32)ftell(f);
 assert(fmp4_parse(read_at,f,bytes,&movie));
 assert(movie.codec==FMP4_AVC&&movie.w==160&&movie.h==90&&movie.fps==8&&movie.count==8);
 for(u32 i=0;i<movie.count;i++){
  u32 n=0,t=0;assert(fmp4_avc_group(&movie,read_at,f,i,group,sizeof group,&n,&t));
  favc_request req={FAVC_MAGIC,n,t,movie.w,movie.h};
  assert(falco_avc_decode(&req,group,&frame)&&frame.status==FAVC_OK);
  u32 varied=0;for(u32 j=2;j<movie.w*movie.h*2;j++)varied+=(frame.rgb565[j]!=frame.rgb565[0]);assert(varied>1000);
 }
 fclose(f);puts("PASS: 8 MP4 AVC Baseline samples decoded to RGB565 using actual container and codec");return 0;
}
