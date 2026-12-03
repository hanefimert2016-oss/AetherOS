/* Bounded ISO BMFF, one constant-rate intra-frame MJPEG video track.
 * No fragmented MP4, MPEG4 Part 2, AVC, AAC, external refs or audio tracks
 * are decoded by this parser. Every sample is inside the local mdat. */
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
 if(!w||w>320||!hgt||hgt>180)return false;
 if(!find(r,stbl,FCC('s','t','t','s'),&ts)||!get(r,ts,4,&entries)||entries!=1||!table(r,ts,8,8,1)||!get(r,ts,8,&samples)||!get(r,ts,12,&delta)||!delta||scale%delta||scale/delta<1||scale/delta>24||!samples||samples>FMP4_MAX_SAMPLES)return false;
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
   if(n<4||n>FMP4_MAX_JPEG||n>mdat.end-at)return false;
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
bool fmp4_parse(fmp4_read_fn fn,void*ctx,u32 length,fmp4_movie*out){
 if(!fn||!out||length<32)return false;out->count=0;reader r={.read=fn,.ctx=ctx,.length=length};
 box file={0,length,0},moov,mdat,ftyp;
 if(!find(&r,file,FCC('f','t','y','p'),&ftyp)||!find(&r,file,FCC('m','o','o','v'),&moov)||!find(&r,file,FCC('m','d','a','t'),&mdat))return false;
 for(u32 p=moov.start,k=0;p<moov.end&&k<256;k++){box b,mdia;if(!next(&r,p,moov.end,&b))return false;
  if(b.type==FCC('t','r','a','k')&&find(&r,b,FCC('m','d','i','a'),&mdia)&&video(&r,mdia,mdat,out))return true;p=b.end;}
 return false;
}

/* Reconstruct Annex B from the nearest declared sync sample. Bounded GOP,
 * no untrusted decoder in the kernel; the worker checks actual SPS/profile. */
bool fmp4_avc_group(const fmp4_movie*m,fmp4_read_fn read,void*ctx,u32 id,u8*out,u32 cap,u32*size,u32*target){
 if(!m||m->codec!=FMP4_AVC||!read||!out||!size||!target||id>=m->count||!m->config_size||m->config_size>sizeof m->config||m->config_size>cap)return false;
 u32 first=id;while(first&&!m->sync[first]){if(id-first>=31u)return false;first--;}
 if(!m->sync[first]||id-first>31u)return false;
 u32 at=m->config_size;for(u32 j=0;j<at;j++)out[j]=m->config[j];
 for(u32 i=first;i<=id;i++){
  fmp4_sample sample=m->sample[i];if(sample.bytes>cap-at||!read(ctx,sample.at,out+at,sample.bytes))return false;
  u32 end=at+sample.bytes;while(at<end){if(end-at<5)return false;u32 n=(u32)out[at]<<24|(u32)out[at+1]<<16|(u32)out[at+2]<<8|out[at+3];
   if(!n||n>end-at-4u||(out[at+4]&128u))return false;
   out[at]=out[at+1]=out[at+2]=0;out[at+3]=1;at+=4u+n;
  }
 }
 *size=at;*target=id-first;return true;
}
