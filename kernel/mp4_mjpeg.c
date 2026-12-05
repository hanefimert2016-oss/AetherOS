/* Bounded ISO BMFF: constant-rate MJPEG or AVC Baseline video,
 * including a strict single-track fragmented subset. Audio tracks, DRM,
 * variable-rate and B-frame timelines are not implemented. */
#include "mp4_mjpeg.h"
typedef struct{u32 start,end,type;} box;
typedef struct{fmp4_read_fn read;void*ctx;u32 length,base,n;u8 cache[4096];} reader;
#define FCC(a,b,c,d) ((u32)(a)<<24|(u32)(b)<<16|(u32)(c)<<8|(u32)(d))
static bool bytes(reader*r,u32 at,u8*p,u32 n){
 if(at>r->length||n>r->length-at)return false;
 while(n){
  if(!r->n||at<r->base||at-r->base>=r->n){r->base=at&~4095u;r->n=r->length-r->base;if(r->n>sizeof r->cache)r->n=sizeof r->cache;if(!r->read(r->ctx,r->base,r->cache,r->n))return false;}
  u32 off=at-r->base,k=r->n-off;if(k>n)k=n;for(u32 i=0;i<k;i++)p[i]=r->cache[off+i];p+=k;at+=k;n-=k;
 }return true;
}
static bool word(reader*r,u32 at,u32*v){u8 b[4];if(!bytes(r,at,b,4))return false;*v=(u32)b[0]<<24|(u32)b[1]<<16|(u32)b[2]<<8|b[3];return true;}
static bool next(reader*r,u32 at,u32 end,box*b){
 if(at>end||end-at<8)return false;u32 n,t;if(!word(r,at,&n)||!word(r,at+4,&t))return false;
 u32 head=8;if(n==1){u32 hi;if(end-at<16||!word(r,at+8,&hi)||hi||!word(r,at+12,&n))return false;head=16;}else if(!n)n=end-at;
 if(n<head||n>end-at)return false;*b=(box){at+head,at+n,t};return true;
}
static bool find(reader*r,box parent,u32 type,box*out){
 u32 count=0;
 for(u32 p=parent.start,k=0;p<parent.end&&k<4096;k++){box b;if(!next(r,p,parent.end,&b))return false;if(b.type==type){if(count++)return false;*out=b;}p=b.end;if(p==parent.end)return count==1;}
 return false;
}
static bool get(reader*r,box b,u32 rel,u32*out){return rel<=b.end-b.start&&b.end-b.start-rel>=4&&word(r,b.start+rel,out);}
static bool table(reader*r,box b,u32 head,u32 stride,u32 n){(void)r;return head<=b.end-b.start&&(u64)stride*n==b.end-b.start-head;}
static bool avc_config(reader*r,box sample,fmp4_movie*out){
 box parent={sample.start+78u,sample.end,0},a;u8 v[6];
 if(!find(r,parent,FCC('a','v','c','C'),&a)||a.end-a.start<7||!bytes(r,a.start,v,6)||v[0]!=1||v[1]!=66||(v[4]&3u)!=3u)return false;
 u32 at=a.start+6u,n=0,count=v[5]&31u;if(!count||count>8u)return false;
 for(u32 type=7;type<=8;type++){
  if(type==8){u8 pps;if(at>=a.end||!bytes(r,at++,&pps,1)||!pps||pps>8u)return false;count=pps;}
  for(u32 i=0;i<count;i++){
   u8 b[2],first;if(a.end-at<2||!bytes(r,at,b,2))return false;at+=2;
   u32 len=(u32)b[0]<<8|b[1];if(!len||len>a.end-at||n+4u>sizeof out->config||len>sizeof out->config-n-4u||!bytes(r,at,&first,1)||(first&31u)!=type)return false;
   out->config[n++]=0;out->config[n++]=0;out->config[n++]=0;out->config[n++]=1;
   if(!bytes(r,at,out->config+n,len))return false;n+=len;at+=len;
  }
 }
 if(at!=a.end)return false;out->config_size=n;return true;
}
static bool video(reader*r,box mdia,box mdat,fmp4_movie*out){
 box h,mdhd,minf,stbl,sd,ts,sc,sz,co;
 u32 handler,flags,scale,entries,delta,samples,def,chunk_count,run_count;
 if(!find(r,mdia,FCC('h','d','l','r'),&h)||!get(r,h,8,&handler)||handler!=FCC('v','i','d','e'))return false;
 if(!find(r,mdia,FCC('m','d','h','d'),&mdhd)||!get(r,mdhd,0,&flags)||(flags>>24)>1||!get(r,mdhd,(flags>>24)?20:12,&scale)||!scale)return false;
 if(!find(r,mdia,FCC('m','i','n','f'),&minf)||!find(r,minf,FCC('s','t','b','l'),&stbl))return false;
 if(!find(r,stbl,FCC('s','t','s','d'),&sd)||!get(r,sd,4,&entries)||entries!=1)return false;
 box sample;if(sd.end-sd.start<16||!next(r,sd.start+8,sd.end,&sample)||sample.end!=sd.end||sample.end-sample.start<78)return false;
 bool avc=sample.type==FCC('a','v','c','1');
 if(!avc&&sample.type!=FCC('m','p','4','v')&&sample.type!=FCC('j','p','e','g')&&sample.type!=FCC('m','j','p','a'))return false;
 out->codec=avc?FMP4_AVC:FMP4_MJPEG;out->config_size=0;
 if(avc&&!avc_config(r,sample,out))return false;
 u32 wh;if(!get(r,sample,24,&wh))return false;u32 w=wh>>16,hgt=wh&65535u;
 if(!w||w>(avc?FAVC_MAX_W:320u)||!hgt||hgt>(avc?FAVC_MAX_H:180u))return false;
 if(!find(r,stbl,FCC('s','t','t','s'),&ts)||!get(r,ts,4,&entries)||entries!=1||!table(r,ts,8,8,1)||!get(r,ts,8,&samples)||!get(r,ts,12,&delta)||!delta||scale%delta||scale/delta<1||scale/delta>(avc?FAVC_MAX_FPS:24u)||!samples||samples>FMP4_MAX_SAMPLES)return false;
 if(!find(r,stbl,FCC('s','t','s','z'),&sz)||!get(r,sz,4,&def)||!get(r,sz,8,&entries)||entries!=samples||!table(r,sz,12,def?0:4,def?0:samples))return false;
 if(!find(r,stbl,FCC('s','t','s','c'),&sc)||!get(r,sc,4,&run_count)||!run_count||run_count>samples||!table(r,sc,8,12,run_count))return false;
 bool wide=false;if(!find(r,stbl,FCC('s','t','c','o'),&co)){if(!find(r,stbl,FCC('c','o','6','4'),&co))return false;wide=true;}
 if(!get(r,co,4,&chunk_count)||!chunk_count||chunk_count>samples||!table(r,co,8,wide?8:4,chunk_count))return false;
 u32 idx=0,run=0,first=0,per=0,desc=0,next_run=0,previous_end=mdat.start;
 if(!get(r,sc,8,&first)||first!=1||!get(r,sc,12,&per)||!get(r,sc,16,&desc)||!per||desc!=1)return false;
 if(run_count>1&&(!get(r,sc,20,&next_run)||next_run<=first||next_run>chunk_count))return false;
 for(u32 chunk=1;chunk<=chunk_count;chunk++){
  if(next_run&&chunk==next_run){
   run++;u32 pos=8+run*12;if(!get(r,sc,pos,&first)||first!=chunk||!get(r,sc,pos+4,&per)||!get(r,sc,pos+8,&desc)||!per||desc!=1)return false;
   next_run=0;if(run+1<run_count&&(!get(r,sc,pos+12,&next_run)||next_run<=first||next_run>chunk_count))return false;
  }
  u32 offset=8+(chunk-1)*(wide?8:4),at;if(wide){u32 hi;if(!get(r,co,offset,&hi)||hi)return false;offset+=4;}
  if(!get(r,co,offset,&at)||at<previous_end||at>mdat.end||per>samples-idx)return false;
  for(u32 j=0;j<per;j++){
   u32 n=def;u8 sig[3];if(!n&&!get(r,sz,12+idx*4,&n))return false;
   if(n<4||n>(avc?FMP4_MAX_AVC_SAMPLE:FMP4_MAX_JPEG)||n>mdat.end-at)return false;
   if(!avc&&(!bytes(r,at,sig,3)||sig[0]!=255||sig[1]!=216||sig[2]!=255))return false;
   out->sample[idx++]=(fmp4_sample){at,n};at+=n;
  }
  previous_end=at;
 }
 if(idx!=samples||run+1!=run_count)return false;
 if(avc){
  box stss;for(u32 i=0;i<samples;i++)out->sync[i]=0;
  if(find(r,stbl,FCC('s','t','s','s'),&stss)){
   u32 count,previous=0;if(!get(r,stss,4,&count)||!count||count>samples||!table(r,stss,8,4,count))return false;
   for(u32 i=0;i<count;i++){u32 a;if(!get(r,stss,8+4*i,&a)||a<=previous||a>samples)return false;out->sync[a-1]=1;previous=a;}
  }else for(u32 i=0;i<samples;i++)out->sync[i]=1;
  if(!out->sync[0])return false;
 }
 out->w=w;out->h=hgt;out->fps=scale/delta;out->count=idx;return true;
}
/* Restricted fMP4 byte stream: a single AVC Baseline track, one traf
 * and one trun per fragment, monotonic decode timestamps, constant frame
 * duration, moof-relative addressing and an adjacent mdat. No encrypted
 * samples, edit-list timing, B frames or guessed sample offsets. */
typedef struct {u32 track,scale,default_duration,default_size,default_flags,delta,sequence;u64 decode_time;} frag_state;
static bool empty_table(reader*r,box stbl,u32 type){
 box b;u32 count;return find(r,stbl,type,&b)&&get(r,b,4,&count)&&count==0&&b.end-b.start==8;
}
static bool fragment_init(reader*r,box moov,fmp4_movie*m,frag_state*f){
 box trak,tkhd,mdia,hdlr,mdhd,minf,stbl,sd,sample,mvex,trex;
 u32 flags,entry,kind,wh,version,desc;
 if(!find(r,moov,FCC('t','r','a','k'),&trak)||
    !find(r,trak,FCC('t','k','h','d'),&tkhd)||!get(r,tkhd,0,&version)||(version>>24)>1||
    !get(r,tkhd,(version>>24)?20:12,&f->track)||!f->track||
    !find(r,trak,FCC('m','d','i','a'),&mdia)||
    !find(r,mdia,FCC('h','d','l','r'),&hdlr)||!get(r,hdlr,8,&kind)||kind!=FCC('v','i','d','e')||
    !find(r,mdia,FCC('m','d','h','d'),&mdhd)||!get(r,mdhd,0,&version)||(version>>24)>1||
    !get(r,mdhd,(version>>24)?20:12,&f->scale)||!f->scale||
    !find(r,mdia,FCC('m','i','n','f'),&minf)||!find(r,minf,FCC('s','t','b','l'),&stbl))return false;
 box edts;if(find(r,trak,FCC('e','d','t','s'),&edts))return false;
 if(!empty_table(r,stbl,FCC('s','t','t','s'))||!empty_table(r,stbl,FCC('s','t','s','c')))return false;
 if(!empty_table(r,stbl,FCC('s','t','c','o'))&&!empty_table(r,stbl,FCC('c','o','6','4')))return false;
 box sz;u32 n;
 if(!find(r,stbl,FCC('s','t','s','z'),&sz)||!get(r,sz,8,&n)||n||sz.end-sz.start!=12)return false;
 if(!find(r,stbl,FCC('s','t','s','d'),&sd)||!get(r,sd,4,&entry)||entry!=1||
    !next(r,sd.start+8,sd.end,&sample)||sample.end!=sd.end||sample.end-sample.start<78||
    sample.type!=FCC('a','v','c','1')||!get(r,sample,24,&wh))return false;
 m->w=wh>>16;m->h=wh&65535u;m->codec=FMP4_AVC;m->config_size=0;m->count=0;
 if(!m->w||m->w>FAVC_MAX_W||!m->h||m->h>FAVC_MAX_H||!avc_config(r,sample,m))return false;
 if(!find(r,moov,FCC('m','v','e','x'),&mvex)||!find(r,mvex,FCC('t','r','e','x'),&trex)||
    !get(r,trex,0,&flags)||flags||trex.end-trex.start!=24||
    !get(r,trex,4,&entry)||entry!=f->track||!get(r,trex,8,&desc)||desc!=1||
    !get(r,trex,12,&f->default_duration)||!get(r,trex,16,&f->default_size)||
    !get(r,trex,20,&f->default_flags))return false;
 return true;
}
static bool take(reader*r,box b,u32*at,u32*v){
 if(!get(r,b,*at,v))return false;*at+=4;return true;
}
static bool fragment_append(reader*r,u32 moof_start,box moof,box mdat,fmp4_movie*m,frag_state*f){
 box mfhd,traf,tfhd,tfdt,trun,crypt;
 u32 ver,seq,flags,id,pos,dur=f->default_duration,size=f->default_size,sflags=f->default_flags;
 if(!find(r,moof,FCC('m','f','h','d'),&mfhd)||!get(r,mfhd,0,&ver)||ver||!get(r,mfhd,4,&seq)||!seq||
    (f->sequence&&seq<=f->sequence)||!find(r,moof,FCC('t','r','a','f'),&traf)||
    !find(r,traf,FCC('t','f','h','d'),&tfhd)||!get(r,tfhd,0,&flags)||
    !(flags&0x020000u)||(flags&~0x02003au)||!get(r,tfhd,4,&id)||id!=f->track)return false;
 if(find(r,traf,FCC('s','e','n','c'),&crypt)||find(r,traf,FCC('s','a','i','z'),&crypt)||find(r,traf,FCC('s','a','i','o'),&crypt))return false;
 pos=8;u32 desc=1;
 if((flags&2u)&&(!take(r,tfhd,&pos,&desc)||desc!=1))return false;
 if((flags&8u)&&!take(r,tfhd,&pos,&dur))return false;
 if((flags&16u)&&!take(r,tfhd,&pos,&size))return false;
 if((flags&32u)&&!take(r,tfhd,&pos,&sflags))return false;
 if(pos!=tfhd.end-tfhd.start||!find(r,traf,FCC('t','f','d','t'),&tfdt)||!get(r,tfdt,0,&ver))return false;
 u32 hi=0,lo;u64 timestamp;
 if(ver==0){if(tfdt.end-tfdt.start!=8||!get(r,tfdt,4,&lo))return false;}
 else if(ver==0x01000000u){if(tfdt.end-tfdt.start!=12||!get(r,tfdt,4,&hi)||!get(r,tfdt,8,&lo))return false;}
 else return false;
 timestamp=((u64)hi<<32)|lo;if(timestamp!=f->decode_time)return false;
 if(!find(r,traf,FCC('t','r','u','n'),&trun)||!get(r,trun,0,&flags)||
    !(flags&1u)||(flags&~0x000f05u)||((flags&4u)&&(flags&0x400u)))return false;
 u32 count,offset,first_flags=sflags;
 if(!get(r,trun,4,&count)||!count||count>FMP4_MAX_SAMPLES-m->count||!get(r,trun,8,&offset)||
    offset>0x7fffffffu||offset>r->length-moof_start)return false;
 u32 at=moof_start+offset;if(at<mdat.start||at>mdat.end)return false;pos=12;
 if((flags&4u)&&!take(r,trun,&pos,&first_flags))return false;
 u32 idx=m->count,delta=f->delta;
 for(u32 j=0;j<count;j++){
  u32 d=dur,n=size,sf=j?sflags:first_flags,cts=0;
  if((flags&0x100u)&&!take(r,trun,&pos,&d))return false;
  if((flags&0x200u)&&!take(r,trun,&pos,&n))return false;
  if((flags&0x400u)&&!take(r,trun,&pos,&sf))return false;
  if((flags&0x800u)&&(!take(r,trun,&pos,&cts)||cts))return false;
  if(!d||!n||n>FMP4_MAX_AVC_SAMPLE||n>mdat.end-at||f->scale%d||f->scale/d<1||f->scale/d>FAVC_MAX_FPS||
     (delta&&d!=delta)||timestamp>~(u64)0-d)return false;
  delta=d;
  /* Validate every length-prefixed NAL, and require a real IDR in a declared
   * random-access sample. The untrusted bitstream decoder remains in CPL3. */
  u32 p=at,end=at+n;bool idr=false;
  while(p<end){u32 len;u8 b;if(end-p<5||!word(r,p,&len)||!len||len>end-p-4||
      !bytes(r,p+4,&b,1)||(b&128u))return false;
   if((b&31u)==5u)idr=true;p+=len+4;}
  bool sync=!(sf&0x10000u);if(sync&&!idr)return false;
  if(idx==0&&!sync)return false;
  m->sample[idx]=(fmp4_sample){at,n};m->sync[idx++]=(u8)sync;at+=n;timestamp+=d;
 }
 if(pos!=trun.end-trun.start)return false;
 m->count=idx;m->fps=f->scale/delta;f->delta=delta;f->decode_time=timestamp;f->sequence=seq;return true;
}
static bool fragmented(reader*r,box file,box moov,fmp4_movie*m){
 frag_state f={0};if(!fragment_init(r,moov,m,&f))return false;
 bool init=false;u32 fragments=0;
 for(u32 at=file.start,k=0;at<file.end&&k<8192;k++){
  box b;if(!next(r,at,file.end,&b))return false;
  if(b.type==FCC('m','o','o','v'))init=true;
  if(b.type==FCC('m','o','o','f')){
   box data;if(!init||!next(r,b.end,file.end,&data)||data.type!=FCC('m','d','a','t')||
      !fragment_append(r,at,b,data,m,&f))return false;
   fragments++;at=data.end;
  }else{if(b.type==FCC('m','d','a','t'))return false;at=b.end;}
  if(at==file.end)return fragments&&m->count;
 }
 return false;
}

bool fmp4_parse(fmp4_read_fn fn,void*ctx,u32 length,fmp4_movie*out){
 if(!fn||!out||length<32)return false;out->count=0;reader r={.read=fn,.ctx=ctx,.length=length};
 box file={0,length,0},moov,mdat,ftyp;
 if(!find(&r,file,FCC('f','t','y','p'),&ftyp)||!find(&r,file,FCC('m','o','o','v'),&moov))return false;
 box mvex;if(find(&r,moov,FCC('m','v','e','x'),&mvex)){
  bool ok=fragmented(&r,file,moov,out);if(!ok)out->count=0;return ok;
 }
 if(!find(&r,file,FCC('m','d','a','t'),&mdat))return false;
 for(u32 p=moov.start,k=0;p<moov.end&&k<256;k++){box b,mdia;if(!next(&r,p,moov.end,&b))return false;
  if(b.type==FCC('t','r','a','k')&&find(&r,b,FCC('m','d','i','a'),&mdia)&&video(&r,mdia,mdat,out))return true;p=b.end;}
 return false;
}

/* Reconstruct Annex B from the nearest declared sync sample. Bounded GOP,
 * no untrusted decoder in the kernel; the worker checks actual SPS/profile. */
bool fmp4_avc_range(const fmp4_movie*m,fmp4_read_fn read,void*ctx,u32 id,u32 frames,u8*out,u32 cap,u32*size,u32*target){
 if(!m||m->codec!=FMP4_AVC||!read||!out||!size||!target||id>=m->count||!frames||frames>m->count-id||frames>FAVC_BATCH_FRAMES||!m->config_size||m->config_size>sizeof m->config||m->config_size>cap)return false;
 u32 first=id;while(first&&!m->sync[first]){if(id-first>=FAVC_MAX_GOP)return false;first--;}
 if(!m->sync[first]||id-first>FAVC_MAX_GOP||frames-1u>FAVC_MAX_GOP-(id-first))return false;
 u32 at=m->config_size;for(u32 j=0;j<at;j++)out[j]=m->config[j];
 for(u32 i=first;i<id+frames;i++){
  fmp4_sample sample=m->sample[i];if(sample.bytes>cap-at||!read(ctx,sample.at,out+at,sample.bytes))return false;
  u32 end=at+sample.bytes;while(at<end){if(end-at<5)return false;u32 n=(u32)out[at]<<24|(u32)out[at+1]<<16|(u32)out[at+2]<<8|out[at+3];
   if(!n||n>end-at-4u||(out[at+4]&128u))return false;
   out[at]=out[at+1]=out[at+2]=0;out[at+3]=1;at+=4u+n;
  }
 }
 *size=at;*target=id-first;return true;
}

bool fmp4_avc_group(const fmp4_movie*m,fmp4_read_fn read,void*ctx,u32 id,u8*out,u32 cap,u32*size,u32*target){return fmp4_avc_range(m,read,ctx,id,1u,out,cap,size,target);}
