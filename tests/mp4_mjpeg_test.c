#include "mp4_mjpeg.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>
static fmp4_movie movie;
static bool read_at(void*ctx,u32 at,u8*p,u32 n){FILE*f=ctx;return !fseek(f,at,SEEK_SET)&&fread(p,1,n,f)==n;}
int main(int argc,char**argv){assert(argc==3);FILE*f=fopen(argv[1],"rb");assert(f);assert(!fseek(f,0,SEEK_END));u32 n=(u32)ftell(f);
 assert(fmp4_parse(read_at,f,n,&movie));assert(movie.w==160&&movie.h==90&&movie.fps==8&&movie.count==8);
 for(u32 i=0;i<movie.count;i++){u8 b[3];assert(read_at(f,movie.sample[i].at,b,3)&&b[0]==255&&b[1]==216&&b[2]==255);}
 assert(!fmp4_parse(read_at,f,n-1,&movie));fclose(f);
 f=fopen(argv[2],"rb");assert(f);assert(!fseek(f,0,SEEK_END));n=(u32)ftell(f);assert(!fmp4_parse(read_at,f,n,&movie));fclose(f);
 puts("PASS: actual FFmpeg MP4/MJPEG sample table, 8 real JPEG frames, truncated and H264 MP4 rejected");return 0;}
