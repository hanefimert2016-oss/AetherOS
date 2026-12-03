/* Bounded authenticated HTTP framing and HTTPS-only URL helpers. */
#include "falco_http.h"
static char low(char c){return c>='A'&&c<='Z'?(char)(c+32):c;}
static bool eqn(const char*a,const char*b,u32 n){for(u32 i=0;i<n;i++)if(low(a[i])!=low(b[i]))return false;return true;}
static bool field(const char*a,u32 n,const char*b){return n==(u32)k_strlen(b)&&eqn(a,b,n);}
static bool urlchar(char c){return(u8)c>=33&&(u8)c<=126&&c!='\\';}
static bool token(char c){return(c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='!'||c=='#'||c=='$'||c=='%'||c=='&'||c==39||c=='*'||c=='+'||c=='.'||c=='^'||c==96||c=='|'||c=='~';}
static i32 line(const char*d,u32 at,u32 n,u32 limit){for(u32 k=at;k+1<n&&k<limit;k++)if(d[k]=='\r'&&d[k+1]=='\n')return (i32)k;return -1;}
static i32 hex(char c){c=low(c);return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;}
static bool num(const char*b,const char*e,u32*out){u32 v=0;if(b==e)return false;for(;b<e;b++){if(*b<'0'||*b>'9'||v>(FH_STREAM_MAX-(u32)(*b-'0'))/10u)return false;v=v*10u+(u32)(*b-'0');if(v>FH_STREAM_MAX)return false;}*out=v;return true;}
static i32 chunk(const char*d,u32 n,u32 at,u32*bytes,char*out,u32 max_body){
    u32 total=0;
    for(u32 budget=0;budget<32768u;budget++){
        i32 end=line(d,at,n,at+256u);if(end<0)return n-at>=256u?FH_BAD:FH_MORE;
        u32 p=at,v=0,digits=0;
        while(p<(u32)end&&d[p]!=';'){i32 x=hex(d[p++]);if(x<0||++digits>8||v>max_body/16u)return FH_BAD;v=v*16u+(u32)x;if(v>max_body)return FH_BAD;}
        if(!digits)return FH_BAD;
        for(;p<(u32)end;p++)if((u8)d[p]<32u||(u8)d[p]>126u)return FH_BAD;
        at=(u32)end+2u;
        if(!v){
            u32 start=at;
            while(true){
                end=line(d,at,n,start+8192u);if(end<0)return n-start>=8192u?FH_BAD:FH_MORE;
                if((u32)end==at){if(at+2u!=n)return FH_BAD;*bytes=total;return FH_DONE;}
                u32 colon=at;while(colon<(u32)end&&token(d[colon]))colon++;
                if(colon==at||colon==(u32)end||d[colon]!=':'||field(d+at,colon-at,"content-length")||field(d+at,colon-at,"transfer-encoding"))return FH_BAD;
                for(u32 k=colon+1;k<(u32)end;k++)if((u8)d[k]<32u&&d[k]!='\t')return FH_BAD;
                at=(u32)end+2u;
            }
        }
        if(v>max_body-total)return FH_BAD;
        if(v>n-at||n-at-v<2u)return FH_MORE;
        if(d[at+v]!='\r'||d[at+v+1]!='\n')return FH_BAD;
        if(out)for(u32 k=0;k<v;k++)out[total+k]=d[at+k];
        total+=v;at+=v+2u;
    }return FH_BAD;
}
static i32 headers_expected(const char*d,u32 n,fh_info*i,u32 expected,u32 max_raw){
    if(!d||!i||n>max_raw)return FH_BAD;
    k_memset(i,0,sizeof *i);i->identity=true;if(n<13)return FH_MORE;
    if((!eqn(d,"HTTP/1.0 ",9)&&!eqn(d,"HTTP/1.1 ",9))||d[12]!=' ')return FH_BAD;
    for(u32 k=9;k<12;k++)if(d[k]<'0'||d[k]>'9')return FH_BAD;
    i->code=(u32)(d[9]-'0')*100u+(u32)(d[10]-'0')*10u+(u32)(d[11]-'0');
    i32 end=line(d,13,n,4096);if(end<0)return n>=4096?FH_BAD:FH_MORE;
    u32 at=(u32)end+2u;bool te=false,ce=false,loc=false;
    while(at<8192u){
        end=line(d,at,n,8192);if(end<0)return n>=8192u?FH_BAD:FH_MORE;
        if((u32)end==at){i->head=at+2u;break;}
        u32 colon=at;while(colon<(u32)end&&token(d[colon]))colon++;
        if(colon==at||colon==(u32)end||d[colon]!=':')return FH_BAD;
        u32 b=colon+1,e=(u32)end;while(b<e&&(d[b]==' '||d[b]=='\t'))b++;while(e>b&&(d[e-1]==' '||d[e-1]=='\t'))e--;
        for(u32 k=b;k<e;k++)if(((u8)d[k]<32u&&d[k]!='\t')||(u8)d[k]==127u)return FH_BAD;
        if(field(d+at,colon-at,"content-length")){
            if(i->length||!num(d+b,d+e,&i->len))return FH_BAD;i->length=true;
        }else if(field(d+at,colon-at,"transfer-encoding")){
            if(te||!field(d+b,e-b,"chunked"))return FH_BAD;te=true;i->chunked=true;
        }else if(field(d+at,colon-at,"content-encoding")){
            if(ce)return FH_BAD;ce=true;i->identity=field(d+b,e-b,"identity");
        }else if(field(d+at,colon-at,"location")){
            if(loc||b==e||e-b>=sizeof i->location)return FH_BAD;loc=true;
            for(u32 k=b;k<e;k++){if(!urlchar(d[k]))return FH_BAD;i->location[k-b]=d[k];}i->location[e-b]=0;
        }
        at=(u32)end+2u;
    }
    if(!i->head||(i->chunked&&i->length))return FH_BAD;
    if(i->code==301||i->code==302||i->code==303||i->code==307||i->code==308)return loc?FH_REDIRECT:FH_BAD;
    if(i->code!=expected||!i->identity)return FH_BAD;
    return FH_DONE;
}
i32 fh_headers(const char*d,u32 n,fh_info*i){return headers_expected(d,n,i,200,FH_RAW);}
i32 fh_browser_headers(const char*d,u32 n,fh_info*i){return headers_expected(d,n,i,200,FH_BROWSER_RAW);}
static i32 parse_limited(const char*d,u32 n,fh_info*i,u32 expected,u32 max_raw,u32 max_body){
    if(expected!=200&&expected!=201)return FH_BAD;
    i32 code=headers_expected(d,n,i,expected,max_raw);if(code!=FH_DONE)return code;
    if(i->chunked)return chunk(d,n,i->head,&i->len,0,max_body);
    if(i->length&&i->len>max_body)return FH_BAD;
    if(!i->length)return n-i->head>max_body?FH_BAD:FH_MORE;
    if(n-i->head>i->len)return FH_BAD;
    return n-i->head==i->len?FH_DONE:FH_MORE;
}
i32 fh_parse_expected(const char*d,u32 n,fh_info*i,u32 expected){return parse_limited(d,n,i,expected,FH_RAW,FH_BODY);}
i32 fh_parse(const char*d,u32 n,fh_info*i){return fh_parse_expected(d,n,i,200);}
i32 fh_browser_parse(const char*d,u32 n,fh_info*i){return parse_limited(d,n,i,200,FH_BROWSER_RAW,FH_BROWSER_BODY);}
static bool normalize_body(char*d,u32*n,u32 cap,u32 head,u32 total,u32 code,u32 max_body){
    if(!d||!n||*n>=cap||head>*n||total>*n-head||total>max_body)return false;
    char header[80]="HTTP/1.1 200 OK\r\nContent-Length: ",digits[12];u32 at=(u32)k_strlen(header),m=0,v=total;
    if(code==201)header[11]='1';else if(code!=200)return false;
    do{digits[m++]=(char)('0'+v%10);v/=10;}while(v);while(m)header[at++]=digits[--m];
    header[at++]='\r';header[at++]='\n';header[at++]='\r';header[at++]='\n';
    if(at+total>=cap)return false;
    if(at>head){for(u32 k=total;k;k--)d[at+k-1]=d[head+k-1];}
    else for(u32 k=0;k<total;k++)d[at+k]=d[head+k];
    for(u32 k=0;k<at;k++)d[k]=header[k];*n=at+total;d[*n]=0;return true;
}
static bool finish_limited(char*d,u32*n,u32 cap,const fh_info*i,u32 max_body,u32 max_raw){
    if(!d||!n||!i||*n>=cap||*n>max_raw||i->head>*n)return false;
    if(!i->chunked)return i->length&&i->len==*n-i->head&&i->len<=max_body;
    u32 total=0;if(chunk(d,*n,i->head,&total,d+i->head,max_body)!=FH_DONE||total!=i->len)return false;
    return normalize_body(d,n,cap,i->head,total,i->code,max_body);
}
bool fh_finish(char*d,u32*n,u32 cap,const fh_info*i){return finish_limited(d,n,cap,i,FH_BODY,FH_RAW);}
bool fh_browser_finish(char*d,u32*n,u32 cap,const fh_info*i){return finish_limited(d,n,cap,i,FH_BROWSER_BODY,FH_BROWSER_RAW);}
static bool finish_close_limited(char*d,u32*n,u32 cap,bool authenticated_close,u32 max_body,u32 max_raw){
    if(!authenticated_close||!d||!n||*n>=cap)return false;
    fh_info info;
    if(headers_expected(d,*n,&info,200,max_raw)!=FH_DONE||info.length||info.chunked)return false;
    if(info.head>*n||*n-info.head>max_body)return false;
    return normalize_body(d,n,cap,info.head,*n-info.head,200,max_body);
}
bool fh_finish_tls_close(char*d,u32*n,u32 cap,bool authenticated_close){return finish_close_limited(d,n,cap,authenticated_close,FH_BODY,FH_RAW);}
bool fh_browser_finish_tls_close(char*d,u32*n,u32 cap,bool authenticated_close){return finish_close_limited(d,n,cap,authenticated_close,FH_BROWSER_BODY,FH_BROWSER_RAW);}
bool fh_split(const char*u,char*host,char*path){
    if(!u||!host||!path)return false;u32 n=(u32)k_strlen(u);
    if(n<9||n>=FH_URL||!eqn(u,"https://",8))return false;
    u32 j=8,h=0;
    while(u[j]&&u[j]!='/'&&u[j]!='?'&&u[j]!='#'){
        char c=low(u[j++]);if(h>=200||!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='.'))return false;host[h++]=c;
    }
    if(!h||host[0]=='.'||host[h-1]=='.')return false;host[h]=0;
    u32 p=0;if(u[j]!='/')path[p++]='/';
    while(u[j]&&u[j]!='#'){if(p>=FH_PATH-1u||!urlchar(u[j]))return false;path[p++]=u[j++];}
    while(u[j]){if(!urlchar(u[j]))return false;j++;}path[p]=0;return true;
}
static bool add(char*d,u32 cap,u32*at,const char*s,u32 n){if(*at>=cap||n>=cap-*at)return false;for(u32 k=0;k<n;k++)d[(*at)++]=s[k];d[*at]=0;return true;}
bool fh_resolve(const char*base,const char*ref,char*out,u32 cap){
    if(!base||!ref||!out||cap<10)return false;u32 n=(u32)k_strlen(ref);if(!n||n>=FH_URL)return false;
    for(u32 k=0;k<n;k++)if(!urlchar(ref[k]))return false;
    char candidate[FH_URL],host[201],path[FH_PATH];u32 at=0;
    if(n>=8&&eqn(ref,"https://",8)){if(!add(candidate,sizeof candidate,&at,ref,n))return false;}
    else if(n>=2&&ref[0]=='/'&&ref[1]=='/'){if(!add(candidate,sizeof candidate,&at,"https:",6)||!add(candidate,sizeof candidate,&at,ref,n))return false;}
    else{
        if(!fh_split(base,host,path))return false;
        for(u32 k=0;k<n&&ref[k]!='/'&&ref[k]!='?'&&ref[k]!='#';k++)if(ref[k]==':')return false;
        if(!add(candidate,sizeof candidate,&at,"https://",8)||!add(candidate,sizeof candidate,&at,host,(u32)k_strlen(host)))return false;
        if(ref[0]!='/'){
            u32 e=0;while(path[e]&&path[e]!='?')e++;
            if(ref[0]=='#')e=(u32)k_strlen(path);else if(ref[0]!='?')while(e&&path[e-1]!='/')e--;
            if(!add(candidate,sizeof candidate,&at,path,e))return false;
        }
        if(!add(candidate,sizeof candidate,&at,ref,n))return false;
    }
    if(!fh_split(candidate,host,path))return false;
    at=0;if(!add(out,cap,&at,"https://",8)||!add(out,cap,&at,host,(u32)k_strlen(host)))return false;
    u32 origin=at,pos=1;bool trailing=false;if(!add(out,cap,&at,"/",1))return false;
    while(path[pos]&&path[pos]!='?'){
        u32 b=pos;while(path[pos]&&path[pos]!='/'&&path[pos]!='?')pos++;u32 len=pos-b;trailing=path[pos]=='/';
        if(len==1&&path[b]=='.')trailing=true;
        else if(len==2&&path[b]=='.'&&path[b+1]=='.'){
            if(at>origin+1){if(out[at-1]=='/')at--;while(at>origin+1&&out[at-1]!='/')at--;out[at]=0;}trailing=true;
        }else if(len){if(out[at-1]!='/'&&!add(out,cap,&at,"/",1))return false;if(!add(out,cap,&at,path+b,len))return false;}
        if(path[pos]=='/')pos++;else break;
    }
    if(trailing&&out[at-1]!='/'&&!add(out,cap,&at,"/",1))return false;
    if(path[pos]=='?'&&!add(out,cap,&at,path+pos,(u32)k_strlen(path+pos)))return false;
    const char*frag=candidate;while(*frag&&*frag!='#')frag++;
    return !*frag||add(out,cap,&at,frag,(u32)k_strlen(frag));
}

/* Explicit HTTPS search destination; URL-encode every non-unreserved byte. */
bool fh_search_url(const char*q,char*out,u32 cap){
 const char*prefix="https://en.wikipedia.org/w/index.php?search=";
 if(q&&q[0]=='y'&&q[1]=='t'&&q[2]==' '){prefix="https://www.youtube.com/results?search_query=";q+=3;}
 if(!q||!*q||!out||!cap)return false;u32 at=0;
 while(*prefix){if(at+1>=cap)return false;out[at++]=*prefix++;}
 const char*hexes="0123456789ABCDEF";bool nonspace=false;
 while(*q){
  u8 c=(u8)*q++;if(c<32u||c==127u)return false;if(c!=' ')nonspace=true;
  bool safe=(c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='.'||c=='_'||c=='~';
  if(at+(safe?1u:3u)>=cap)return false;
  if(safe)out[at++]=(char)c;else{out[at++]='%';out[at++]=hexes[c>>4];out[at++]=hexes[c&15u];}
 }
 out[at]=0;return nonspace;
}

bool fh_youtube_host(const char*h){
 if(!h)return false;u32 n=(u32)k_strlen(h);
 return field(h,n,"youtube.com")||field(h,n,"www.youtube.com")||field(h,n,"m.youtube.com")||field(h,n,"youtu.be")||field(h,n,"www.youtube-nocookie.com");
}
u32 fh_media_kind(const char*p){
 if(!p)return 0;const char*e=p,*dot=0;
 while(*e&&*e!='?'&&*e!='#'){if(*e=='/')dot=0;else if(*e=='.')dot=e;e++;}
 if(!dot)return 0;u32 n=(u32)(e-dot);
 if(n==4&&eqn(dot,".mp4",4))return FH_MEDIA_MP4;
 if(n==4&&eqn(dot,".mp3",4))return FH_MEDIA_MP3;
 if(n==4&&eqn(dot,".wav",4))return FH_MEDIA_WAV;
 if(n==4&&eqn(dot,".aac",4))return FH_MEDIA_AAC;
 if(n==5&&eqn(dot,".fvid",5))return FH_MEDIA_FVID;
 return 0;
}
