#include "falco_source_buffer.h"
#include "../workers/falco_avc_aac_abi.h"
#include <stdio.h>
#include <assert.h>
#include <string.h>
int falco_avc_decode(const favc_request*,const unsigned char*,favc_result*);
int falco_aac_decode(const faac_request*,const unsigned char*,faac_result*);
static fms_source v,a;
static u8 file[FMS_MAX_BYTES],packet[FAVC_INPUT];
static favc_result frames;
static faac_result pcm;
static u32 load(const char*p){FILE*f=fopen(p,"rb");assert(f);u32 n=fread(file,1,sizeof file,f);assert(feof(f));fclose(f);assert(n);return n;}
static u32 hash(const u8*p,u32 n){u32 h=2166136261u;while(n--)h=(h^*p++)*16777619u;return h;}
static void check(const char*path,int edit){
 u32 n=load(path),bytes,target,num,idx;
 fms_init(&v,file,sizeof file,FMS_VIDEO);fms_init(&a,file,sizeof file,FMS_AUDIO);
 assert(fms_open_file(&v,n)&&fms_open_file(&a,n));
 assert(v.classic&&a.classic&&v.w==320&&v.h==180&&v.count>=25&&a.count>=45&&a.channels==2&&a.scale==48000);
 assert(a.first_playable==(u32)edit&&a.samples[a.first_playable].pts==0);
 assert(fms_at(&a,0,&idx)&&idx==a.first_playable);
 u64 actual=1;assert(fms_audio_seek(&a,0,&idx,&actual)&&idx==a.first_playable&&actual==0);
 assert(fms_audio_seek(&a,750000,&idx,&actual)&&actual<=750000&&750000-actual<=22000&&idx>a.first_playable);
 assert(fms_audio_seek(&a,~(u64)0,&idx,&actual)&&idx==a.count-1&&actual<fms_us(&a,a.end_ticks));
 assert(!fms_audio_seek(&v,0,&idx,&actual));
 puts("PASS AAC seek boundary, priming exclusion, forward seek, end clamp and wrong-track rejection");
 assert(fms_video_range(&v,0,4,packet,sizeof packet,&bytes,&target)&&target==0);
 favc_request req={FAVC_MAGIC,bytes,target,v.w,v.h,4};
 assert(falco_avc_decode(&req,packet,&frames)&&frames.status==FAVC_OK&&frames.frames==4);
 u32 size=v.w*v.h*2;
 assert(hash(frames.rgb565,size)!=hash(frames.rgb565+3*size,size));
 req.frames=FAVC_BATCH_FRAMES+1;assert(!falco_avc_decode(&req,packet,&frames));
 assert(!fms_video_range(&v,v.count-1,2,packet,sizeof packet,&bytes,&target));
 assert(fms_audio_group(&a,a.first_playable,8,packet,sizeof packet,&bytes,&num)&&num==8);
 faac_request ar={FAAC_MAGIC,bytes,edit};
 assert(falco_aac_decode(&ar,packet,&pcm)&&pcm.status==FAAC_OK&&pcm.consumed==bytes&&pcm.frames==8192);
 unsigned nonzero=0;for(u32 k=0;k<pcm.frames*2;k++)nonzero+=pcm.pcm[k]!=0;assert(nonzero>1000);
 assert(fms_at(&v,500000,&idx)&&idx>=10);
 u64 v_end=fms_us(&v,v.end_ticks),a_end=fms_us(&a,a.end_ticks);
 assert(v_end>900000&&a_end>900000&&(v_end>a_end?v_end-a_end:a_end-v_end)<100000);
 /* Damage a real chunk table offset. The parser must not read outside mdat. */
 u32 corrupt=0;
 for(u32 i=4;i+16<n;i++)if(!memcmp(file+i,"stco",4)){corrupt=i+12;break;}
 assert(corrupt);memset(file+corrupt,0,4);
 fms_init(&v,file,sizeof file,FMS_VIDEO);fms_init(&a,file,sizeof file,FMS_AUDIO);
 bool vok=fms_open_file(&v,n),aok=fms_open_file(&a,n);assert(!vok||!aok);
 printf("PASS ordinary MP4 %s edit, rational video timing, four decoded AVC frames, real AAC PCM, corrupt chunk rejection\n",edit?"with priming":"without");
}
int main(int argc,char**argv){assert(argc==3);check(argv[1],0);check(argv[2],1);return 0;}
