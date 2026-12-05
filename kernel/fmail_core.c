/* Fmail bounded provider protocol. No heap, sockets, HTML rendering or
 * global credential persistence; response offsets are never trusted blindly. */
#include "fmail_core.h"
static u32 sl(const char*s){u32 n=0;if(s)while(s[n])n++;return n;}
static bool eq(const char*a,const char*b){if(!a||!b)return false;while(*a&&*a==*b){a++;b++;}return *a==*b;}
static bool alpha(char c){return(c>='A'&&c<='Z')||(c>='a'&&c<='z');}
static bool digit(char c){return c>='0'&&c<='9';}
static int hx(char c){return digit(c)?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;}
static void wipe(void*p,u32 n){volatile u8*d=p;while(n--)*d++=0;}
static bool put(char*out,u32 cap,u32*at,char c){if(!cap||*at>=cap-1)return false;out[(*at)++]=c;out[*at]=0;return true;}
static bool add(char*out,u32 cap,u32*at,const char*s){if(!s)return false;while(*s)if(!put(out,cap,at,*s++))return false;return true;}
static bool encoded(char*out,u32 cap,u32*at,const char*s){static const char hex[]="0123456789ABCDEF";if(!s)return false;for(;*s;s++){u8 c=(u8)*s;if(alpha((char)c)||digit((char)c)||c=='-'||c=='_'||c=='.'||c=='~'){if(!put(out,cap,at,(char)c))return false;}else if(!put(out,cap,at,'%')||!put(out,cap,at,hex[c>>4])||!put(out,cap,at,hex[c&15]))return false;}return true;}
bool fm_client_id(const char*s){if(!s||sl(s)!=36)return false;for(u32 i=0;i<36;i++)if(i==8||i==13||i==18||i==23){if(s[i]!='-')return false;}else if(hx(s[i])<0)return false;return true;}
bool fm_bearer(const char*s){if(!s||!*s)return false;for(u32 i=0;s[i];i++){char c=s[i];if(i>=FM_TOKEN_CAP-1||!(alpha(c)||digit(c)||c=='-'||c=='_'||c=='.'||c=='~'||c=='+'||c=='/'||c=='='))return false;}return true;}
bool fm_address(const char*s){if(!s)return false;u32 n=sl(s),ats=0,mark=0;if(n<3||n>=FM_EMAIL_CAP)return false;for(u32 i=0;i<n;i++){char c=s[i];if(c=='@'){ats++;mark=i;}else if(!(alpha(c)||digit(c)||c=='.'||c=='_'||c=='-'||c=='+'||c=='%'))return false;}return ats==1&&mark>0&&mark<n-1&&s[mark-1]!='.'&&s[mark+1]!='.'&&s[n-1]!='.';}
/* The TLS broker takes an enum, never a caller-supplied host/URL. Only the
 * message ID path component may vary and it is percent encoded. */
bool fm_target(u32 op,const char*id,char*path,u32 cap,const char**host,bool*post,bool*auth){
 if(!path||!cap||!host||!post||!auth)return false;path[0]=0;u32 n=0;*post=*auth=false;
 *host="login.microsoftonline.com";
 if(op==FM_MS_DEVICE||op==FM_MS_TOKEN){*post=true;return add(path,cap,&n,op==FM_MS_DEVICE?"/common/oauth2/v2.0/devicecode":"/common/oauth2/v2.0/token");}
 *host="graph.microsoft.com";*auth=true;
 if(op==FM_MS_PROFILE)return add(path,cap,&n,"/v1.0/me?$select=id,mail,userPrincipalName");
 if(op==FM_MS_INBOX)return add(path,cap,&n,"/v1.0/me/mailFolders/inbox/messages?$top=20&$select=id,subject,from,receivedDateTime,isRead,bodyPreview&$orderby=receivedDateTime%20desc");
 if(op==FM_MS_SEND){*post=true;return add(path,cap,&n,"/v1.0/me/sendMail");}
 if(op==FM_MS_MESSAGE&&id&&*id&&sl(id)<FM_ID_CAP&&!eq(id,".")&&!eq(id,"..")){
  for(u32 i=0;id[i];i++)if((u8)id[i]<33||(u8)id[i]>126)return false;
  return add(path,cap,&n,"/v1.0/me/messages/")&&encoded(path,cap,&n,id)&&add(path,cap,&n,"?$select=body");
 }
 return false;
}
bool fm_device_request(const char*client,char*out,u32 cap){u32 n=0;if(!out||!cap)return false;out[0]=0;return fm_client_id(client)&&add(out,cap,&n,"client_id=")&&add(out,cap,&n,client)&&add(out,cap,&n,"&scope=User.Read%20Mail.Read%20Mail.Send%20offline_access");}
bool fm_token_request(const char*client,const char*secret,bool refresh,char*out,u32 cap){
 u32 n=0;if(!out||!cap)return false;out[0]=0;
 if(!fm_client_id(client)||!secret||!*secret||sl(secret)>=FM_TOKEN_CAP)return false;
 for(u32 i=0;secret[i];i++)if((u8)secret[i]<33||(u8)secret[i]>126)return false;
 return add(out,cap,&n,"client_id=")&&add(out,cap,&n,client)&&add(out,cap,&n,refresh?"&grant_type=refresh_token&refresh_token=":"&grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code&device_code=")&&encoded(out,cap,&n,secret);
}
/* Strict bounded JSON tokenizer; object fields are direct children, and
 * skipping a subtree uses a validated token end index. */
#define JT_MAX 2048u
enum {JT_STRING=1,JT_OBJECT,JT_ARRAY,JT_NUMBER,JT_TRUE,JT_FALSE,JT_NULL};
typedef struct {u32 lo,hi,end;u8 type;} jt;
static jt t[JT_MAX];static u32 nt,pos,lim;static const char*src;
static void ws(void){while(pos<lim&&(src[pos]==' '||src[pos]=='\t'||src[pos]=='\r'||src[pos]=='\n'))pos++;}
static bool jsstr(void){if(pos>=lim||src[pos++]!='"')return false;while(pos<lim){u8 c=(u8)src[pos++];if(c=='"')return true;if(c<32)return false;if(c=='\\'){if(pos>=lim)return false;c=(u8)src[pos++];if(c=='u'){if(lim-pos<4)return false;for(u32 i=0;i<4;i++)if(hx(src[pos++])<0)return false;}else if(c!='"'&&c!='\\'&&c!='/'&&c!='b'&&c!='f'&&c!='n'&&c!='r'&&c!='t')return false;}}return false;}
static bool literal(const char*s){while(*s){if(pos>=lim||src[pos++]!=*s++)return false;}return true;}
static bool value(u32 depth){
 ws();if(depth>16||pos>=lim||nt>=JT_MAX)return false;
 u32 id=nt++;t[id].lo=pos;char c=src[pos];
 if(c=='"'){t[id].type=JT_STRING;if(!jsstr())return false;}
 else if(c=='{'||c=='['){bool obj=c=='{';t[id].type=obj?JT_OBJECT:JT_ARRAY;char close=obj?'}':']';pos++;ws();if(pos<lim&&src[pos]==close)pos++;else for(;;){
  if(obj){ws();if(pos>=lim||src[pos]!='"'||!value(depth+1))return false;ws();if(pos>=lim||src[pos++]!=':')return false;}
  if(!value(depth+1))return false;ws();if(pos>=lim)return false;char sep=src[pos++];if(sep==close)break;if(sep!=',')return false;
 }}
 else if(c=='t'||c=='f'||c=='n'){t[id].type=c=='t'?JT_TRUE:c=='f'?JT_FALSE:JT_NULL;if(!literal(c=='t'?"true":c=='f'?"false":"null"))return false;}
 else{t[id].type=JT_NUMBER;if(c=='-')pos++;if(pos>=lim)return false;if(src[pos]=='0')pos++;else{if(src[pos]<'1'||src[pos]>'9')return false;while(pos<lim&&digit(src[pos]))pos++;}if(pos<lim&&src[pos]=='.'){pos++;if(pos>=lim||!digit(src[pos]))return false;while(pos<lim&&digit(src[pos]))pos++;}if(pos<lim&&(src[pos]=='e'||src[pos]=='E')){pos++;if(pos<lim&&(src[pos]=='+'||src[pos]=='-'))pos++;if(pos>=lim||!digit(src[pos]))return false;while(pos<lim&&digit(src[pos]))pos++;}}
 t[id].hi=pos;t[id].end=nt;return true;
}
static bool parse(const char*s,u32 n){if(!s||!n||n>=FM_HTTP_CAP)return false;src=s;lim=n;nt=pos=0;if(!value(0))return false;ws();return pos==lim&&t[0].type==JT_OBJECT;}
static bool keyeq(u32 i,const char*k){return i<nt&&t[i].type==JT_STRING&&t[i].hi-t[i].lo==sl(k)+2u&&({bool ok=true;for(u32 j=0;k[j];j++)if(src[t[i].lo+1+j]!=k[j])ok=false;ok;});}
#define NONE 0xffffffffu
static u32 field(u32 i,const char*k){if(i>=nt||t[i].type!=JT_OBJECT)return NONE;u32 found=NONE;for(u32 j=i+1;j<t[i].end;){u32 v=t[j].end;if(v>=t[i].end)return NONE;if(keyeq(j,k)){if(found!=NONE)return NONE;found=v;}j=t[v].end;}return found;}
static bool utf8(char*out,u32 cap,u32*at,u32 x,bool clip){
 char b[4];u32 n=0;if(x<128)b[n++]=(char)x;else if(x<2048){b[n++]=(char)(0xc0|(x>>6));b[n++]=(char)(0x80|(x&63));}else if(x<65536){b[n++]=(char)(0xe0|(x>>12));b[n++]=(char)(0x80|((x>>6)&63));b[n++]=(char)(0x80|(x&63));}else{b[n++]=(char)(0xf0|(x>>18));b[n++]=(char)(0x80|((x>>12)&63));b[n++]=(char)(0x80|((x>>6)&63));b[n++]=(char)(0x80|(x&63));}
 if(n>cap-1-*at)return clip;for(u32 j=0;j<n;j++)put(out,cap,at,b[j]);return true;
}
static bool string(u32 i,char*out,u32 cap,bool clip){
 if(i>=nt||t[i].type!=JT_STRING||!out||!cap)return false;u32 at=0,p=t[i].lo+1,end=t[i].hi-1;out[0]=0;
 while(p<end){u32 x=(u8)src[p++];if(x=='\\'){char e=src[p++];if(e=='u'){x=0;for(u32 j=0;j<4;j++)x=x*16u+(u32)hx(src[p++]);if(x>=0xd800&&x<=0xdbff){if(end-p<6||src[p++]!='\\'||src[p++]!='u')return false;u32 y=0;for(u32 j=0;j<4;j++){int v=hx(src[p++]);if(v<0)return false;y=y*16u+(u32)v;}if(y<0xdc00||y>0xdfff)return false;x=0x10000u+((x-0xd800u)<<10)+(y-0xdc00u);}else if(x>=0xdc00&&x<=0xdfff)return false;}else{x=e=='n'?10:e=='r'?13:e=='t'?9:e=='b'?8:e=='f'?12:(u8)e;}}
 else if(x>=128){u32 n=x>=0xf0&&x<=0xf4?3:x>=0xe0&&x<=0xef?2:x>=0xc2&&x<=0xdf?1:0;if(!n||end-p<n)return false;u32 min=n==1?128:n==2?2048:65536;x&=n==1?31:n==2?15:7;for(u32 j=0;j<n;j++){u8 b=(u8)src[p++];if((b&0xc0)!=0x80)return false;x=(x<<6)|(b&63);}if(x<min||x>0x10ffff||(x>=0xd800&&x<=0xdfff))return false;}
 if(!x)return false;if(x<32||x==127){if(!clip)return false;x=x==10?10:32;}
 if(!utf8(out,cap,&at,x,clip))return false;
 }
 return true;
}
static bool get(u32 i,const char*k,char*out,u32 cap,bool clip){return string(field(i,k),out,cap,clip);}
static bool number(u32 i,u32*out){if(i>=nt||t[i].type!=JT_NUMBER)return false;u32 x=0;for(u32 p=t[i].lo;p<t[i].hi;p++){if(!digit(src[p])||x>429496729u||(x==429496729u&&src[p]>'5'))return false;x=x*10u+(u32)(src[p]-'0');}*out=x;return true;}
bool fm_parse_device(const char*s,u32 n,fm_device*out){if(!out)return false;wipe(out,sizeof *out);char uri[96];if(!parse(s,n)||!get(0,"device_code",out->device,sizeof out->device,false)||!get(0,"user_code",out->code,sizeof out->code,false)||!get(0,"verification_uri",uri,sizeof uri,false)||(!eq(uri,"https://microsoft.com/devicelogin")&&!eq(uri,"https://www.microsoft.com/devicelogin"))||!number(field(0,"expires_in"),&out->expires)||!number(field(0,"interval"),&out->interval)||out->expires<30||out->expires>1800||!out->interval||out->interval>60||!*out->code||!*out->device){wipe(out,sizeof *out);return false;}if(out->interval<5)out->interval=5;return true;}
bool fm_parse_tokens(const char*s,u32 n,fm_tokens*out){if(!out)return false;wipe(out,sizeof *out);char ty[16];if(!parse(s,n)||!get(0,"token_type",ty,sizeof ty,false)||!eq(ty,"Bearer")||!get(0,"access_token",out->access,sizeof out->access,false)||!fm_bearer(out->access)||!number(field(0,"expires_in"),&out->expires)||!out->expires||out->expires>86400u){wipe(out,sizeof *out);return false;}u32 r=field(0,"refresh_token");if(r!=NONE&&!string(r,out->refresh,sizeof out->refresh,false)){wipe(out,sizeof *out);return false;}return true;}
bool fm_parse_profile(const char*s,u32 n,fm_profile*out){if(!out)return false;wipe(out,sizeof *out);if(!parse(s,n)||!get(0,"id",out->id,sizeof out->id,false)||!*out->id)return false;if(!get(0,"mail",out->email,sizeof out->email,false)||!fm_address(out->email)){if(!get(0,"userPrincipalName",out->email,sizeof out->email,false)||!fm_address(out->email))return false;}return true;}
static bool date_ok(const char*s){u32 n=sl(s);if(n<20||n==21||n>39||s[4]!='-'||s[7]!='-'||s[10]!='T'||s[13]!=':'||s[16]!=':'||s[n-1]!='Z')return false;for(u32 i=0;i<19;i++)if(i!=4&&i!=7&&i!=10&&i!=13&&i!=16&&!digit(s[i]))return false;for(u32 i=19;i<n-1;i++)if(i==19?s[i]!='.':!digit(s[i]))return false;return true;}
bool fm_parse_inbox(const char*s,u32 n,fm_inbox*out){
 if(!out)return false;wipe(out,sizeof *out);if(!parse(s,n))return false;u32 a=field(0,"value");if(a>=nt||t[a].type!=JT_ARRAY)return false;
 for(u32 j=a+1;j<t[a].end;j=t[j].end){
  if(out->count>=FM_MESSAGES||t[j].type!=JT_OBJECT)goto fail;fm_message*m=&out->items[out->count];
  if(!get(j,"id",m->id,sizeof m->id,false)||!*m->id||!get(j,"receivedDateTime",m->date,sizeof m->date,false)||!date_ok(m->date))goto fail;
  for(u32 k=0;k<out->count;k++)if(eq(m->id,out->items[k].id))goto fail;
  u32 b=field(j,"isRead");if(b>=nt||(t[b].type!=JT_TRUE&&t[b].type!=JT_FALSE))goto fail;m->read=t[b].type==JT_TRUE;
  if(!get(j,"subject",m->subject,sizeof m->subject,true))m->subject[0]=0;
  if(!get(j,"bodyPreview",m->preview,sizeof m->preview,true))m->preview[0]=0;
  u32 from=field(j,"from"),email=field(from,"emailAddress");if(!get(email,"address",m->sender,sizeof m->sender,true))m->sender[0]=0;
  out->count++;
 }
 return true;
fail:wipe(out,sizeof *out);return false;
}
bool fm_parse_text(const char*s,u32 n,char*out,u32 cap){if(!out||!cap)return false;out[0]=0;if(!parse(s,n))return false;u32 b=field(0,"body");char type[16];return get(b,"contentType",type,sizeof type,false)&&(eq(type,"text")||eq(type,"Text"))&&get(b,"content",out,cap,true);}
bool fm_parse_error(const char*s,u32 n,char*out,u32 cap){return parse(s,n)&&get(0,"error",out,cap,false);}
static bool quoted(char*out,u32 cap,u32*at,const char*s){static const char hex[]="0123456789abcdef";if(!s||!put(out,cap,at,'"'))return false;for(;*s;s++){u8 c=(u8)*s;if(c=='"'||c=='\\'){if(!put(out,cap,at,'\\')||!put(out,cap,at,(char)c))return false;}else if(c<32){if(!add(out,cap,at,"\\u00")||!put(out,cap,at,hex[c>>4])||!put(out,cap,at,hex[c&15]))return false;}else if(!put(out,cap,at,(char)c))return false;}return put(out,cap,at,'"');}
bool fm_send_json(const char*to,const char*subject,const char*body,char*out,u32 cap){u32 n=0;if(!out||!cap)return false;out[0]=0;if(!fm_address(to)||!subject||!body||sl(subject)>=FM_SUBJECT_CAP||sl(body)>=FM_BODY_CAP)return false;return add(out,cap,&n,"{\"message\":{\"subject\":")&&quoted(out,cap,&n,subject)&&add(out,cap,&n,",\"body\":{\"contentType\":\"Text\",\"content\":")&&quoted(out,cap,&n,body)&&add(out,cap,&n,"},\"toRecipients\":[{\"emailAddress\":{\"address\":")&&quoted(out,cap,&n,to)&&add(out,cap,&n,"}}]},\"saveToSentItems\":true}");}
u32 fm_commit_inbox(fm_account*a,const fm_inbox*b){if(!a||!a->used||!b||b->count>FM_MESSAGES)return 0;u32 fresh=0,unread=0;for(u32 i=0;i<b->count;i++){const fm_message*m=&b->items[i];if(m->read)continue;unread++;bool old=false;for(u32 j=0;j<a->inbox.count;j++)if(eq(m->id,a->inbox.items[j].id)){old=true;break;}if(a->synced&&!old)fresh++;}a->inbox=*b;a->unread=unread;a->synced=true;if(a->new_count<100000u)a->new_count+=fresh;return fresh;}
/* UTC ISO timestamps may omit fractional seconds. Compare the fractional
 * part with zero padding, rather than sorting '.' before 'Z'. */
static int compare(const char*a,const char*b){for(u32 i=0;i<19;i++)if(a[i]!=b[i])return (u8)a[i]-(u8)b[i];a+=19;b+=19;if(*a=='.')a++;if(*b=='.')b++;while(digit(*a)||digit(*b)){int x=digit(*a)?*a++-'0':0,y=digit(*b)?*b++-'0':0;if(x!=y)return x-y;}return 0;}
u32 fm_view(const fm_account*a,i32 selected,fm_ref*out,u32 cap){if(!a||!out||selected>=(i32)FM_ACCOUNTS||selected< -1)return 0;u32 n=0;for(u32 i=0;i<FM_ACCOUNTS;i++){if(!a[i].used||(selected>=0&&(u32)selected!=i))continue;for(u32 j=0;j<a[i].inbox.count&&j<FM_MESSAGES;j++){
 fm_ref r={(u8)i,(u8)j};u32 p=0;while(p<n&&compare(a[out[p].account].inbox.items[out[p].index].date,a[i].inbox.items[j].date)>=0)p++;if(p>=cap)continue;if(n<cap)n++;for(u32 k=n-1;k>p;k--)out[k]=out[k-1];out[p]=r;
 }}return n;}
