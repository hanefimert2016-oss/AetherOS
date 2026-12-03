#include "../workers/falco_avc_aac_abi.h"
#include <stdio.h>
#include <assert.h>
int falco_avc_decode(const favc_request*,const unsigned char*,favc_result*);
int falco_aac_decode(const faac_request*,const unsigned char*,faac_result*);
static unsigned char in[FAVC_INPUT];static favc_result video;static faac_result audio;
int main(int argc,char**argv){
 assert(argc==3);FILE*f=fopen(argv[1],"rb");assert(f);unsigned n=fread(in,1,sizeof in,f);assert(feof(f));fclose(f);
 favc_request v={FAVC_MAGIC,n,2,160,90};assert(falco_avc_decode(&v,in,&video)&&video.status==FAVC_OK&&video.width==160&&video.height==90);
 unsigned varied=0;for(unsigned i=2;i<160*90*2u;i++)if(video.rgb565[i]!=video.rgb565[0])varied++;assert(varied>1000);
 v.bytes=1;assert(!falco_avc_decode(&v,in,&video));
 f=fopen(argv[2],"rb");assert(f);n=fread(in,1,sizeof in,f);assert(feof(f));fclose(f);
 faac_request a={FAAC_MAGIC,n,0};assert(falco_aac_decode(&a,in,&audio)&&audio.status==FAAC_OK&&audio.frames>4096&&audio.frames<=FAAC_MAX_FRAMES&&audio.consumed<=n);
 unsigned nonzero=0;for(unsigned i=0;i<audio.frames*2u;i++)nonzero+=audio.pcm[i]!=0;assert(nonzero>1000);
 a.bytes=6;assert(!falco_aac_decode(&a,in,&audio));
 puts("PASS: actual H264 Baseline picture and AAC-LC PCM decoded; malformed input rejected");
}
