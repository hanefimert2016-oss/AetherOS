#include "../workers/falco_mp3_decode.h"
#include <stdio.h>
#include <assert.h>
static unsigned char input[FM3_INPUT];static fm3_request req;static fm3_result out;
int main(int argc,char**argv){
 assert(argc==2);FILE*f=fopen(argv[1],"rb");assert(f);assert(!fseek(f,0,SEEK_END));long size=ftell(f);assert(size>0);unsigned at=0,frames=0;int nonzero=0;
 req.magic=FM3_MAGIC;req.reset=1;
 while(at<(unsigned)size){
  assert(!fseek(f,at,SEEK_SET));req.size=(unsigned)fread(input,1,sizeof input,f);req.final=(at+req.size==(unsigned)size);
  assert(falco_mp3_decode(&req,input,&out));assert(out.status==FM3_OK&&out.consumed&&out.consumed<=req.size&&out.frames<=FM3_FRAMES);
  for(unsigned i=0;i<out.frames*2u;i++)if(out.pcm[i])nonzero=1;
  frames+=out.frames;at+=out.consumed;req.reset=0;req.phase=out.phase;req.rate=out.rate;memcpy(req.state,out.state,FM3_STATE);
 }
 fclose(f);assert(frames>48000u&&nonzero);printf("PASS: MP3 decoded %u actual PCM frames, nonzero samples\n",frames);
 req.magic=0;assert(!falco_mp3_decode(&req,input,&out));return 0;
}