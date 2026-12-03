#include "falco_source_buffer.h"
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
static u8 raw[FMS_MAX_BYTES],video[FMS_MAX_BYTES],audio[FMS_MAX_BYTES],packet[96000];
static fms_source v,a;
static u32 load(const char*p){FILE*f=fopen(p,"rb");assert(f);u32 n=fread(raw,1,sizeof raw,f);assert(feof(f));fclose(f);return n;}
static void feed(fms_source*s,u32 n){for(u32 at=0;at<n;){u32 k=(at%137)+1;if(k>n-at)k=n-at;if(!fms_append(s,raw+at,k)){fprintf(stderr,"append failed at %u/%u, parsed=%u, count=%u, track=%u, scale=%u\n",at,n,s->parsed,s->count,s->track,s->scale);abort();}at+=k;}assert(fms_end(s));}
int main(int argc,char**argv){
 assert(argc==4);u32 n=load(argv[1]),bytes,target,num,idx;
 fms_init(&v,video,sizeof video,FMS_VIDEO);fms_init(&a,audio,sizeof audio,FMS_AUDIO);feed(&v,n);feed(&a,n);
 assert(v.count>=16&&a.count>=90&&v.w==160&&v.h==90&&a.scale==48000&&a.channels==2);
 for(u32 i=0;i<v.count;i++){assert(fms_video_group(&v,i,packet,sizeof packet,&bytes,&target));assert(bytes>0&&target<32);}
 for(u32 i=0;i<a.count;){assert(fms_audio_group(&a,i,8,packet,sizeof packet,&bytes,&num));assert(bytes>7&&packet[0]==255&&packet[1]==0xf1);i+=num;}
 assert(fms_at(&v,1500000,&idx)&&fms_us(&v,v.samples[idx].pts)<=1500000);
 u32 old=v.used;fms_remove_before(&v,1500000);assert(v.used<old&&v.samples[0].sync);
 assert(fms_video_group(&v,0,packet,sizeof packet,&bytes,&target));
 fms_init(&v,video,sizeof video,FMS_VIDEO);n=load(argv[2]);feed(&v,n);assert(v.count==16);
 fms_init(&a,audio,sizeof audio,FMS_AUDIO);n=load(argv[3]);feed(&a,n);assert(a.count>=90);
 fms_init(&v,video,sizeof video,FMS_VIDEO);n=load(argv[2]);assert(fms_append(&v,raw,n-1));assert(!fms_end(&v));
 fms_init(&v,video,32,FMS_VIDEO);assert(!fms_append(&v,raw,33));assert(v.used==0);
 const u8 bad[]={0,0,0,4,'f','t','y','p'};assert(!fms_append(&v,bad,sizeof bad)&&v.failed);
 puts("PASS real muxed + separate fragmented AVC/AAC, incremental byte splits, timestamps, Annex B/ADTS, eviction and malformed input");return 0;
}
