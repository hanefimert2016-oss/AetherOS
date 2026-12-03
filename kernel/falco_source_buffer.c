/* Bounded incremental ISO BMFF backend; no JS DOM compatibility claim.
 * One selected AVC Baseline or AAC-LC track per source, including muxed input. */
#include "falco_source_buffer.h"
#define T(a,b,c,d) ((u32)(a)<<24|(u32)(b)<<16|(u32)(c)<<8|(u32)(d))
typedef struct {u32 at,p,end,t;} box;
static u32 be(const u8*p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static void cp(u8*d,const u8*s,u32 n){for(u32 i=0;i<n;i++)d[i]=s[i];}
static bool box_at(const fms_source*s,u32 at,u32 end,box*b){
 if(at>end||end-at<8)return false;
 u32 n=be(s->data+at),head=8;
 if(n==1){if(end-at<16||be(s->data+at+8))return false;n=be(s->data+at+12);head=16;}
 if(n<head||n>end-at)return false;
 *b=(box){at,at+head,at+n,be(s->data+at+4)};return true;
}
static bool val(const fms_source*s,box b,u32 rel,u32*v){
 if(rel>b.end-b.p||b.end-b.p-rel<4)return false;*v=be(s->data+b.p+rel);return true;
}
static bool take(const fms_source*s,box b,u32*pos,u32*v){if(!val(s,b,*pos,v))return false;*pos+=4;return true;}
static bool find(const fms_source*s,box p,u32 t,box*out){
 bool seen=false;u32 at=p.p;
 while(at<p.end){box b;if(!box_at(s,at,p.end,&b))return false;
  if(b.t==t){if(seen)return false;seen=true;*out=b;}at=b.end;}
 return seen;
}
static bool has(const fms_source*s,box p,u32 t){
 for(u32 at=p.p;at<p.end;){box b;if(!box_at(s,at,p.end,&b))return true;if(b.t==t)return true;at=b.end;}return false;
}
static bool avcc(fms_source*s,box e){
 if(e.end-e.p<78)return false;
 u32 wh=be(s->data+e.p+24);s->w=wh>>16;s->h=wh&65535u;
 if(!s->w||s->w>320||!s->h||s->h>180)return false;
 box a,p={0,e.p+78,e.end,0};
 if(!find(s,p,T('a','v','c','C'),&a)||a.end-a.p<7)return false;
 const u8*v=s->data+a.p;if(v[0]!=1||v[1]!=66||(v[4]&3)!=3)return false;
 u32 at=a.p+6,count=v[5]&31,n=0;
 for(u32 type=7;type<=8;type++){
  if(type==8){if(at>=a.end)return false;count=s->data[at++];}
  if(!count||count>8)return false;
  for(u32 j=0;j<count;j++){
   if(a.end-at<2)return false;u32 len=(u32)s->data[at]<<8|s->data[at+1];at+=2;
   if(!len||len>a.end-at||n+4>sizeof s->config||len>sizeof s->config-n-4||(s->data[at]&31)!=type)return false;
   s->config[n++]=0;s->config[n++]=0;s->config[n++]=0;s->config[n++]=1;cp(s->config+n,s->data+at,len);n+=len;at+=len;
  }
 }
 if(at!=a.end)return false;s->config_size=n;return true;
}
/* ISO 14496-1 ES_Descriptor -> DecoderConfigDescriptor -> ASC. */
static bool desc(const u8*d,u32*at,u32 end,u8 tag,u32*limit){
 if(*at>=end||d[(*at)++]!=tag)return false;u32 n=0;
 for(u32 i=0;i<4;i++){if(*at>=end)return false;u8 x=d[(*at)++];n=(n<<7)|(x&127);
  if(!(x&128)){if(n>end-*at)return false;*limit=*at+n;return true;}}
 return false;
}
static bool aacconf(fms_source*s,box e){
 if(e.end-e.p<28)return false;const u8*d=s->data;
 if(d[e.p+8]||d[e.p+9])return false;
 box es,p={0,e.p+28,e.end,0};
 if(!find(s,p,T('e','s','d','s'),&es)||es.end-es.p<4||be(d+es.p))return false;
 u32 at=es.p+4,limit,dc,asc;if(!desc(d,&at,es.end,3,&limit)||limit-at<3)return false;
 at+=2;u8 flags=d[at++];
 if(flags&128){if(limit-at<2)return false;at+=2;}
 if(flags&64){if(at>=limit)return false;u32 n=d[at++];if(n>limit-at)return false;at+=n;}
 if(flags&32){if(limit-at<2)return false;at+=2;}
 if(!desc(d,&at,limit,4,&dc)||dc-at<13||d[at]!=0x40||((d[at+1]>>2)&63)!=5)return false;
 at+=13;if(!desc(d,&at,dc,5,&asc)||asc-at<2)return false;
 u32 object=d[at]>>3,index=((d[at]&7)<<1)|(d[at+1]>>7),ch=(d[at+1]>>3)&15;
 if(object!=2||(index!=3&&index!=4)||(ch!=1&&ch!=2)||(d[at+1]&7))return false;
 if(s->scale!=(index==3?48000u:44100u))return false;
 s->aac_index=index;s->channels=ch;return true;
}
static bool track_init(fms_source*s,box moov){
 box mvex;bool chosen=false;
 if(!find(s,moov,T('m','v','e','x'),&mvex))return false;
 for(u32 at=moov.p;at<moov.end;){box tr,md,h,tk,mdhd,minf,stbl,sd,e;u32 type,ver,id,scale,n;
  if(!box_at(s,at,moov.end,&tr))return false;at=tr.end;
  if(tr.t!=T('t','r','a','k'))continue;
  if(!find(s,tr,T('m','d','i','a'),&md)||!find(s,md,T('h','d','l','r'),&h)||!val(s,h,8,&type))return false;
  if(type!=(s->kind==FMS_VIDEO?T('v','i','d','e'):T('s','o','u','n')))continue;
  if(chosen||has(s,tr,T('e','d','t','s'))||!find(s,tr,T('t','k','h','d'),&tk)||!val(s,tk,0,&ver)||(ver>>24)>1||!val(s,tk,(ver>>24)?20:12,&id)||!id||
     !find(s,md,T('m','d','h','d'),&mdhd)||!val(s,mdhd,0,&ver)||(ver>>24)>1||!val(s,mdhd,(ver>>24)?20:12,&scale)||!scale||
     !find(s,md,T('m','i','n','f'),&minf)||!find(s,minf,T('s','t','b','l'),&stbl)||!find(s,stbl,T('s','t','s','d'),&sd)||!val(s,sd,4,&n)||n!=1||
     !box_at(s,sd.p+8,sd.end,&e)||e.end!=sd.end)return false;
  box sz,ts,sc,co;u32 z;
  if(!find(s,stbl,T('s','t','s','z'),&sz)||!val(s,sz,8,&z)||z||
     !find(s,stbl,T('s','t','t','s'),&ts)||!val(s,ts,4,&z)||z||
     !find(s,stbl,T('s','t','s','c'),&sc)||!val(s,sc,4,&z)||z||
     (!find(s,stbl,T('s','t','c','o'),&co)&&!find(s,stbl,T('c','o','6','4'),&co))||!val(s,co,4,&z)||z)return false;
  s->track=id;s->scale=scale;
  if(s->kind==FMS_VIDEO?(e.t!=T('a','v','c','1')||!avcc(s,e)):(e.t!=T('m','p','4','a')||!aacconf(s,e)))return false;
  chosen=true;
 }
 if(!chosen)return false;bool defaults=false;
 for(u32 at=mvex.p;at<mvex.end;){box tr;u32 id,v,entry;
  if(!box_at(s,at,mvex.end,&tr))return false;at=tr.end;if(tr.t!=T('t','r','e','x'))continue;
  if(!val(s,tr,4,&id))return false;if(id!=s->track)continue;
  if(defaults||tr.end-tr.p!=24||!val(s,tr,0,&v)||v||!val(s,tr,8,&entry)||entry!=1||
     !val(s,tr,12,&s->def_duration)||!val(s,tr,16,&s->def_size)||!val(s,tr,20,&s->def_flags))return false;defaults=true;
 }
 return defaults;
}
static bool samples(fms_source*s,box moof,box mdat,box traf,u32*count,u64*end,bool*timed){
 box h,t;u32 flags,id,pos,dur=s->def_duration,size=s->def_size,sf=s->def_flags,ver,hi=0,lo,descid=1;
 if(!find(s,traf,T('t','f','h','d'),&h)||!val(s,h,0,&flags)||!val(s,h,4,&id))return false;
 if(id!=s->track)return true;
 if(!(flags&0x020000u)||(flags&~0x02003au)||has(s,traf,T('s','e','n','c'))||has(s,traf,T('s','a','i','z'))||has(s,traf,T('s','a','i','o')))return false;
 pos=8;
 if((flags&2)&&(!take(s,h,&pos,&descid)||descid!=1))return false;
 if((flags&8)&&!take(s,h,&pos,&dur))return false;
 if((flags&16)&&!take(s,h,&pos,&size))return false;
 if((flags&32)&&!take(s,h,&pos,&sf))return false;
 if(pos!=h.end-h.p||!find(s,traf,T('t','f','d','t'),&t)||!val(s,t,0,&ver))return false;
 if(ver==0){if(t.end-t.p!=8||!val(s,t,4,&lo))return false;}
 else if(ver==0x01000000u){if(t.end-t.p!=12||!val(s,t,4,&hi)||!val(s,t,8,&lo))return false;}
 else return false;
 u64 ts=((u64)hi<<32)|lo,limit=(u64)s->scale*604800u;
 if(ts>limit||(*timed&&ts!=*end))return false;
 u32 runs=0,previous_end=mdat.p;
 for(u32 at=traf.p;at<traf.end;){box tr;u32 n,off,first=sf;
  if(!box_at(s,at,traf.end,&tr))return false;at=tr.end;if(tr.t!=T('t','r','u','n'))continue;
  if(!val(s,tr,0,&flags)||(flags&~0x000f05u)||((flags&4)&&(flags&0x400))||!val(s,tr,4,&n)||!n||n>FMS_MAX_SAMPLES-*count)return false;
  pos=8;u32 p=previous_end;
  if(flags&1){if(!take(s,tr,&pos,&off)||off>0x7fffffffu||off>s->used-moof.at)return false;p=moof.at+off;}
  else if(!runs)return false;
  if(p<previous_end||p<mdat.p||p>mdat.end)return false;
  if((flags&4)&&!take(s,tr,&pos,&first))return false;
  for(u32 i=0;i<n;i++){
   u32 d=dur,z=size,f=i?sf:first,c=0;
   if((flags&0x100)&&!take(s,tr,&pos,&d))return false;
   if((flags&0x200)&&!take(s,tr,&pos,&z))return false;
   if((flags&0x400)&&!take(s,tr,&pos,&f))return false;
   if((flags&0x800)&&(!take(s,tr,&pos,&c)||c))return false;
   if(!d||!z||z>mdat.end-p||d>limit-ts)return false;
   bool sync=!(f&0x10000u);
   if(s->kind==FMS_AUDIO){if(z>8184||d>1024)return false;sync=true;}
   else {
    if(z>96000||d>s->scale||((u64)d*60u<s->scale))return false;
    u32 q=p,last=p+z;bool idr=false;
    while(q<last){if(last-q<5)return false;u32 len=be(s->data+q);u8 b=s->data[q+4];if(!len||len>last-q-4||(b&128))return false;if((b&31)==5)idr=true;q+=len+4;}
    if((sync&&!idr)||(!*timed&&!*count&&!sync))return false;
   }
   s->samples[(*count)++]=(fms_sample){p,z,d,ts,(u8)sync};p+=z;ts+=d;*timed=true;
  }
  if(pos!=tr.end-tr.p)return false;previous_end=p;runs++;
 }
 if(!runs)return false;*end=ts;return true;
}
static bool fragment(fms_source*s,box moof,box mdat){
 box mf;u32 seq,v,count=s->count,selected=0;u64 end=s->end_ticks;bool timed=s->has_time;
 if(!find(s,moof,T('m','f','h','d'),&mf)||!val(s,mf,0,&v)||v||!val(s,mf,4,&seq)||!seq||(s->sequence&&seq<=s->sequence))return false;
 for(u32 at=moof.p;at<moof.end;){box tr,h;u32 id;
  if(!box_at(s,at,moof.end,&tr))return false;at=tr.end;if(tr.t!=T('t','r','a','f'))continue;
  if(!find(s,tr,T('t','f','h','d'),&h)||!val(s,h,4,&id))return false;
  if(id==s->track){if(selected++||!samples(s,moof,mdat,tr,&count,&end,&timed))return false;}
 }
 s->count=count;s->end_ticks=end;s->has_time=timed;s->sequence=seq;return true;
}
/* 0 = incomplete, 1 = complete, -1 = invalid. */
static int top(const fms_source*s,u32 at,box*b){
 if(at>s->used)return -1;if(s->used-at<8)return 0;u32 n=be(s->data+at),head=8;
 if(n==1){if(s->used-at<16)return 0;if(be(s->data+at+8))return -1;n=be(s->data+at+12);head=16;}
 if(n<head||n>s->cap)return -1;if(n>s->used-at)return 0;
 *b=(box){at,at+head,at+n,be(s->data+at+4)};return 1;
}
void fms_init(fms_source*s,u8*data,u32 cap,u32 kind){
 if(!s)return;/* Explicitly clear without a large stack temporary. */
 u8*p=(u8*)s;for(u32 i=0;i<sizeof *s;i++)p[i]=0;
 s->data=data;s->cap=cap>FMS_MAX_BYTES?FMS_MAX_BYTES:cap;s->kind=kind;
 if(!data||!cap||(kind!=FMS_VIDEO&&kind!=FMS_AUDIO))s->failed=true;
}
bool fms_append(fms_source*s,const u8*data,u32 n){
 if(!s||s->failed||s->ended||(!data&&n)||n>s->cap-s->used)return false;
 cp(s->data+s->used,data,n);s->used+=n;
 while(s->parsed<s->used){box b,m;int r=top(s,s->parsed,&b);if(r<0)goto fail;if(!r)break;
  if(b.t==T('f','t','y','p')){if(s->seen_ftyp||s->initialized||b.end-b.p<8)goto fail;s->seen_ftyp=true;}
  else if(b.t==T('m','o','o','v')){if(!s->seen_ftyp||s->initialized||!track_init(s,b))goto fail;s->initialized=true;}
  else if(b.t==T('m','o','o','f')){
   if(!s->initialized)goto fail;r=top(s,b.end,&m);if(r<0)goto fail;if(!r)break;
   if(m.t!=T('m','d','a','t')||!fragment(s,b,m))goto fail;b.end=m.end;
  }else if(b.t==T('m','d','a','t'))goto fail;
  s->parsed=b.end;
 }
 return true;
fail:s->failed=true;return false;
}
bool fms_end(fms_source*s){
 if(!s||s->failed||!s->initialized||!s->count||s->parsed!=s->used)return false;s->ended=true;return true;
}
u64 fms_us(const fms_source*s,u64 ticks){return s&&s->scale?(ticks/s->scale)*1000000u+(ticks%s->scale)*1000000u/s->scale:0;}
bool fms_at(const fms_source*s,u64 us,u32*out){
 if(!s||!out||!s->count||us<fms_us(s,s->samples[0].pts))return false;
 u32 lo=0,hi=s->count;while(lo+1<hi){u32 m=lo+(hi-lo)/2;if(fms_us(s,s->samples[m].pts)<=us)lo=m;else hi=m;}*out=lo;return true;
}
bool fms_video_group(const fms_source*s,u32 id,u8*out,u32 cap,u32*bytes,u32*target){
 if(!s||s->failed||s->kind!=FMS_VIDEO||!out||!bytes||!target||id>=s->count||!s->config_size||s->config_size>cap)return false;
 u32 first=id;while(first&&!s->samples[first].sync){if(id-first>=31)return false;first--;}
 if(!s->samples[first].sync)return false;u32 at=s->config_size;cp(out,s->config,at);
 for(u32 i=first;i<=id;i++){fms_sample a=s->samples[i];if(a.size>cap-at||a.offset>s->used||a.size>s->used-a.offset)return false;
  cp(out+at,s->data+a.offset,a.size);u32 end=at+a.size;
  while(at<end){if(end-at<5)return false;u32 n=be(out+at);if(!n||n>end-at-4)return false;out[at]=out[at+1]=out[at+2]=0;out[at+3]=1;at+=n+4;}
 }
 *bytes=at;*target=id-first;return true;
}
bool fms_audio_group(const fms_source*s,u32 first,u32 max,u8*out,u32 cap,u32*bytes,u32*count){
 if(!s||s->failed||s->kind!=FMS_AUDIO||!out||!bytes||!count||first>=s->count||!max||max>8)return false;
 u32 at=0,begin=first?first-1:first,end=first+max;if(end>s->count)end=s->count;
 for(u32 i=begin;i<end;i++){fms_sample a=s->samples[i];u32 len=a.size+7;
  if(len>cap-at||a.offset>s->used||a.size>s->used-a.offset)return false;
  u8*h=out+at;h[0]=255;h[1]=0xf1;h[2]=(u8)(0x40|(s->aac_index<<2)|(s->channels>>2));h[3]=(u8)((s->channels<<6)|(len>>11));h[4]=(u8)(len>>3);h[5]=(u8)((len<<5)|31);h[6]=0xfc;
  cp(h+7,s->data+a.offset,a.size);at+=len;
 }
 *bytes=at;*count=end-first;return true;
}
void fms_remove_before(fms_source*s,u64 us){
 if(!s||s->failed||!s->count)return;u32 i;
 if(!fms_at(s,us,&i))return;
 if(s->kind==FMS_VIDEO){while(i&&!s->samples[i].sync)i--;}else if(i)i--;
 if(!i)return;u32 offset=s->samples[i].offset;if(offset>s->parsed||offset>s->used)return;
 for(u32 j=0;j<s->used-offset;j++)s->data[j]=s->data[j+offset];
 for(u32 j=i;j<s->count;j++){s->samples[j-i]=s->samples[j];s->samples[j-i].offset-=offset;}
 s->count-=i;s->used-=offset;s->parsed-=offset;
}
