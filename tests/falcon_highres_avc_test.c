#include "mp4_mjpeg.h"
#include "../workers/falco_avc_aac_abi.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>
int falco_avc_decode(const favc_request*,const unsigned char*,favc_result*);
static fmp4_movie movie;
static favc_result frame;
static u8 group[FAVC_INPUT];
static bool read_at(void*ctx,u32 at,u8*p,u32 n){FILE*f=ctx;return !fseek(f,(long)at,SEEK_SET)&&fread(p,1,n,f)==n;}
static u32 size_of(FILE*f){assert(!fseek(f,0,SEEK_END));long n=ftell(f);assert(n>0&&n<0x7fffffffL);return (u32)n;}
static void decode_file(const char*path,u32 w,u32 h,u32 fps){
 FILE*f=fopen(path,"rb");assert(f);u32 bytes=size_of(f);
 assert(fmp4_parse(read_at,f,bytes,&movie));
 assert(movie.codec==FMP4_AVC&&movie.w==w&&movie.h==h&&movie.fps==fps&&movie.count>=2);
 u32 hashes[2]={0};
 for(u32 j=0;j<2;j++){
   u32 id=j?movie.count-1:0,n=0,target=0;
   assert(fmp4_avc_group(&movie,read_at,f,id,group,sizeof group,&n,&target));
   favc_request req={FAVC_MAGIC,n,target,w,h};
   assert(favc_large_request(&req));
   assert(falco_avc_decode(&req,group,&frame)&&frame.status==FAVC_OK&&frame.width==w&&frame.height==h);
   u32 varied=0,hash=2166136261u;
   for(u32 k=0;k<w*h*2u;k++){varied+=frame.rgb565[k]!=frame.rgb565[0];hash=(hash^frame.rgb565[k])*16777619u;}
   assert(varied>w*h/10u);hashes[j]=hash;
 }
 assert(hashes[0]!=hashes[1]);
 u32 n=0,target=0;assert(fmp4_avc_range(&movie,read_at,f,0,2,group,sizeof group,&n,&target)&&target==0);
 favc_request batch={FAVC_MAGIC,n,target,w,h,2};
 assert(falco_avc_decode(&batch,group,&frame)&&frame.frames==2&&frame.status==FAVC_OK);
 u32 first=2166136261u,second=2166136261u,size=w*h*2u;
 for(u32 k=0;k<size;k++){first=(first^frame.rgb565[k])*16777619u;second=(second^frame.rgb565[size+k])*16777619u;}
 assert(first!=second&&first==hashes[0]);
 printf("PASS: %ux%u consecutive frames decoded in a single isolated-compatible batch\n",w,h);
 fclose(f);
 printf("PASS: actual %ux%u/%u fps AVC Baseline container, first and last changing frames decoded to RGB565\n",w,h,fps);
}
int main(int argc,char**argv){
 assert(argc==4);decode_file(argv[1],1280,720,30);decode_file(argv[2],1920,1080,60);
 FILE*f=fopen(argv[3],"rb");assert(f);u32 bytes=size_of(f);
 assert(!fmp4_parse(read_at,f,bytes,&movie));fclose(f);
 puts("PASS: unsupported High profile refused rather than misdecoded");return 0;
}
