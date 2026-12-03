#include "mp4_mjpeg.h"
#include "../workers/falco_avc_aac_abi.h"
#include <stdio.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
int falco_avc_decode(const favc_request*,const unsigned char*,favc_result*);
static fmp4_movie movie;
static favc_result frame;
static u8 group[FAVC_INPUT],file[512*1024];
static u32 length;
static bool read_at(void*ctx,u32 at,u8*p,u32 n){(void)ctx;if(at>length||n>length-at)return false;memcpy(p,file+at,n);return true;}
static u32 find_fourcc(const char*s){for(u32 i=4;i+4<=length;i++)if(!memcmp(file+i,s,4))return i;return 0;}
int main(int argc,char**argv){
 assert(argc==2);FILE*f=fopen(argv[1],"rb");assert(f);length=fread(file,1,sizeof file,f);assert(feof(f));fclose(f);
 assert(fmp4_parse(read_at,0,length,&movie));assert(movie.codec==FMP4_AVC&&movie.w==160&&movie.h==90&&movie.fps==8&&movie.count==16);
 assert(movie.sync[0]&&movie.sync[8]&&!movie.sync[1]&&!movie.sync[9]);
 unsigned previous=0,changes=0;
 for(u32 i=0;i<movie.count;i++){
  u32 n=0,t=0;assert(fmp4_avc_group(&movie,read_at,0,i,group,sizeof group,&n,&t));assert(t==i%8);
  favc_request req={FAVC_MAGIC,n,t,movie.w,movie.h};
  assert(falco_avc_decode(&req,group,&frame)&&frame.status==FAVC_OK);
  unsigned hash=2166136261u;for(u32 j=0;j<movie.w*movie.h*2;j++)hash=(hash^frame.rgb565[j])*16777619u;
  if(i&&hash!=previous)changes++;previous=hash;
 }
 assert(changes>8);
 u32 at=find_fourcc("trun");assert(at&&at+16<length);u8 saved=file[at+12];file[at+12]=127;
 assert(!fmp4_parse(read_at,0,length,&movie));file[at+12]=saved;
 at=find_fourcc("tfdt");assert(at&&at+12<length);saved=file[at+11];file[at+11]=1;
 assert(!fmp4_parse(read_at,0,length,&movie));file[at+11]=saved;
 assert(fmp4_parse(read_at,0,length,&movie));
 puts("PASS: two actual fMP4 fragments, 16 changing AVC frames, sync samples, timestamp and offset rejection");return 0;
}
