#ifndef FAPP_SDK_H
#define FAPP_SDK_H
/* FAPP/1 bounded integer SDK. No shell expansion, dynamic dispatch or I/O. */
#include "falcon.h"
#define FSDK_VARS 32u
#define FSDK_NAME 16u
#define FSDK_REPEAT 64u
#define FSDK_BUTTONS 12u
#define FSDK_MIN (-2147483647LL-1LL)
#define FSDK_MAX 2147483647LL
typedef struct {char name[FSDK_NAME+1u];i32 value;} fsdk_var;
#define FSDK_TEXT_FIELDS 4u
#define FSDK_TEXT_BYTES 64u
typedef struct {char name[FSDK_NAME+1u],value[FSDK_TEXT_BYTES+1u];} fsdk_text_var;
typedef struct {fsdk_var vars[FSDK_VARS];fsdk_text_var texts[FSDK_TEXT_FIELDS];} fsdk_state;
typedef struct {const char *p;u32 n;} fsdk_word;
typedef void (*fsdk_emit)(const char *);
enum {FSDK_NONE,FSDK_LET,FSDK_ADD,FSDK_SUB,FSDK_MUL,FSDK_DIV,FSDK_MOD,FSDK_SHOW,FSDK_VARS_OP,FSDK_RESET,FSDK_HELP,FSDK_REPEAT_OP,FSDK_WHEN,FSDK_MIN_OP,FSDK_MAX_OP,FSDK_CLAMP,FSDK_ABS,FSDK_NEG,FSDK_INC,FSDK_DEC,FSDK_SWAP,FSDK_UNSET,FSDK_SHOWTEXT,FSDK_CLEARTEXT,FSDK_TEXTLEN};
typedef struct {fsdk_word w[8];u32 n,op,start,repeats,compare;} fsdk_plan;
static inline bool fsdk_eq(fsdk_word w,const char*s){u32 i=0;while(i<w.n&&s[i]&&w.p[i]==s[i])i++;return i==w.n&&!s[i];}
static inline u32 fsdk_op(fsdk_word w){
 const char*names[]={"","let","add","sub","mul","div","mod","show","vars","resetvars","sdkhelp","repeat","when","min","max","clamp","abs","neg","inc","dec","swap","unsetvar","showtext","cleartext","textlen"};
 for(u32 i=1;i<sizeof names/sizeof names[0];i++)if(fsdk_eq(w,names[i]))return i;
 return FSDK_NONE;
}
static inline bool fsdk_name(fsdk_word w){
 if(!w.n||w.n>FSDK_NAME||w.p[0]<'a'||w.p[0]>'z')return false;
 for(u32 i=1;i<w.n;i++){char c=w.p[i];if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'))return false;}
 return true;
}
static inline bool fsdk_int(fsdk_word w,i32*out){
 if(!w.n)return false;u32 i=0;bool neg=w.p[0]=='-';if(neg)i++;if(i==w.n)return false;
 i64 v=0,limit=neg?-FSDK_MIN:FSDK_MAX;
 for(;i<w.n;i++){char c=w.p[i];if(c<'0'||c>'9')return false;v=v*10+c-'0';if(v>limit)return false;}
 *out=(i32)(neg?-v:v);return true;
}
static inline bool fsdk_operand(fsdk_word w){i32 n;if(w.n>1&&w.p[0]=='@')return fsdk_name((fsdk_word){w.p+1,w.n-1});return fsdk_int(w,&n);}
static inline bool fsdk_mutates(u32 op){
 return (op>=FSDK_LET&&op<=FSDK_MOD)||(op>=FSDK_MIN_OP&&op<=FSDK_SWAP);
}
static inline bool fsdk_simple(fsdk_word*w,u32 n,u32 op){
 if(op>=FSDK_LET&&op<=FSDK_MOD)return n==3&&fsdk_name(w[1])&&fsdk_operand(w[2]);
 if(op==FSDK_MIN_OP||op==FSDK_MAX_OP)return n==3&&fsdk_name(w[1])&&fsdk_operand(w[2]);
 if(op==FSDK_CLAMP)return n==4&&fsdk_name(w[1])&&fsdk_operand(w[2])&&fsdk_operand(w[3]);
 if(op==FSDK_SWAP)return n==3&&fsdk_name(w[1])&&fsdk_name(w[2]);
 if((op>=FSDK_ABS&&op<=FSDK_DEC)||op==FSDK_UNSET)return n==2&&fsdk_name(w[1]);
 if(op==FSDK_SHOWTEXT||op==FSDK_CLEARTEXT)return n==2&&fsdk_name(w[1]);
 if(op==FSDK_TEXTLEN)return n==3&&fsdk_name(w[1])&&fsdk_name(w[2]);
 if(op==FSDK_SHOW)return n==2&&fsdk_operand(w[1]);
 return (op==FSDK_VARS_OP||op==FSDK_RESET||op==FSDK_HELP)&&n==1;
}
/* 0: non-SDK command, 1: valid SDK command, -1: recognized but invalid. */
static inline i32 fsdk_parse(const char*line,u32 len,fsdk_plan*p){
 if(!line||!len)return 0;u32 end=0;while(end<len&&line[end]!=' ')end++;
 u32 op=fsdk_op((fsdk_word){line,end});if(!op)return 0;
 if(len>180)return -1;p->n=0;p->op=op;p->start=0;p->repeats=1;p->compare=0;
 for(u32 i=0;i<len;){while(i<len&&line[i]==' ')i++;if(i==len)break;u32 st=i;while(i<len&&line[i]!=' ')i++;if(p->n>=8)return -1;p->w[p->n++]=(fsdk_word){line+st,i-st};}
 if(op==FSDK_REPEAT_OP){i32 n;if(p->n<3||!fsdk_int(p->w[1],&n)||n<1||n>(i32)FSDK_REPEAT)return -1;
  p->start=2;p->repeats=(u32)n;p->op=fsdk_op(p->w[2]);if(!fsdk_mutates(p->op))return -1;
 }else if(op==FSDK_WHEN){
  if(p->n<5||!fsdk_operand(p->w[1])||!fsdk_operand(p->w[3]))return -1;
  const char*cmp[]={"eq","ne","lt","le","gt","ge"};for(u32 j=0;j<6;j++)if(fsdk_eq(p->w[2],cmp[j]))p->compare=j+1;
  if(!p->compare)return -1;p->start=4;p->op=fsdk_op(p->w[4]);if(!fsdk_mutates(p->op)&&p->op!=FSDK_SHOW&&p->op!=FSDK_UNSET)return -1;
 }
 return fsdk_simple(p->w+p->start,p->n-p->start,p->op)?1:-1;
}
static inline u32 fsdk_length(const char*s){u32 n=0;while(s[n])n++;return n;}
static inline i32 fsdk_text_find(const fsdk_state*s,fsdk_word name){
 for(u32 i=0;i<FSDK_TEXT_FIELDS;i++)if(s->texts[i].name[0]&&fsdk_eq(name,s->texts[i].name))return (i32)i;
 return -1;
}
static inline bool fsdk_text_define(fsdk_state*s,const char*name){
 fsdk_word w={name,fsdk_length(name)};if(!fsdk_name(w)||fsdk_text_find(s,w)>=0)return false;
 for(u32 i=0;i<FSDK_TEXT_FIELDS;i++)if(!s->texts[i].name[0]){
   for(u32 j=0;j<w.n;j++)s->texts[i].name[j]=name[j];
   s->texts[i].name[w.n]=0;s->texts[i].value[0]=0;return true;
 }return false;
}
static inline const char*fsdk_text_get(const fsdk_state*s,const char*name){
 i32 i=fsdk_text_find(s,(fsdk_word){name,fsdk_length(name)});return i<0?0:s->texts[i].value;
}
/* Text is data, never substituted into commands. Editing is end-of-line,
 * bounded ASCII; no clipboard, password capture, shell expansion or I/O. */
static inline bool fsdk_text_edit(fsdk_state*s,const char*name,i32 key){
 i32 i=fsdk_text_find(s,(fsdk_word){name,fsdk_length(name)});if(i<0)return false;
 char*p=s->texts[i].value;u32 n=fsdk_length(p);
 if(key==8){if(n)p[n-1]=0;return true;}
 if(key==127){p[0]=0;return true;}
 if(key<32||key>126||n>=FSDK_TEXT_BYTES)return false;
 p[n]=(char)key;p[n+1]=0;return true;
}
static inline void fsdk_reset(fsdk_state*s){for(u32 i=0;i<FSDK_VARS;i++){s->vars[i].name[0]=0;s->vars[i].value=0;}for(u32 i=0;i<FSDK_TEXT_FIELDS;i++)s->texts[i].value[0]=0;}
static inline i32 fsdk_find(const fsdk_state*s,fsdk_word w){for(u32 i=0;i<FSDK_VARS;i++)if(s->vars[i].name[0]&&fsdk_eq(w,s->vars[i].name))return (i32)i;return -1;}
static inline bool fsdk_value(const fsdk_state*s,fsdk_word w,i32*v){
 if(w.n>1&&w.p[0]=='@'){i32 i=fsdk_find(s,(fsdk_word){w.p+1,w.n-1});if(i<0)return false;*v=s->vars[i].value;return true;}
 return fsdk_int(w,v);
}
static inline void fsdk_decimal(i32 v,char*out){char rev[12];u32 n=0,at=0;u64 x=v<0?(u64)-(i64)v:(u64)v;if(v<0)out[at++]='-';do{rev[n++]=(char)('0'+x%10);x/=10;}while(x);while(n)out[at++]=rev[--n];out[at]=0;}
static inline bool fsdk_apply(fsdk_state*s,const fsdk_plan*p,fsdk_emit emit){
 const fsdk_word*w=p->w+p->start;u32 op=p->op;i32 v;
 if(op==FSDK_SHOWTEXT||op==FSDK_CLEARTEXT||op==FSDK_TEXTLEN){
  i32 index=fsdk_text_find(s,w[1]);if(index<0)return false;
  if(op==FSDK_SHOWTEXT){if(emit)emit(s->texts[index].value);return true;}
  if(op==FSDK_CLEARTEXT){s->texts[index].value[0]=0;return true;}
  i32 slot=fsdk_find(s,w[2]);if(slot<0){for(u32 j=0;j<FSDK_VARS;j++)if(!s->vars[j].name[0]){slot=(i32)j;break;}}
  if(slot<0)return false;
  for(u32 j=0;j<w[2].n;j++)s->vars[slot].name[j]=w[2].p[j];s->vars[slot].name[w[2].n]=0;
  s->vars[slot].value=(i32)fsdk_length(s->texts[index].value);return true;
 }
 if(op==FSDK_SHOW){if(!fsdk_value(s,w[1],&v))return false;char b[16];fsdk_decimal(v,b);if(emit)emit(b);return true;}
 if(op==FSDK_RESET){fsdk_reset(s);if(emit)emit("Variables cleared");return true;}
 if(op==FSDK_HELP){if(emit){emit("let NAME VALUE | add/sub/mul/div/mod NAME VALUE");emit("show VALUE | vars | resetvars | @name = variable");emit("min/max NAME VALUE | clamp NAME LOW HIGH");emit("abs/neg/inc/dec/unsetvar NAME | swap NAME NAME");emit("repeat 1..64 ACTION | when A eq/ne/lt/le/gt/ge B ACTION");emit("showtext/cleartext NAME | textlen NAME INTEGER_NAME");}return true;}
 if(op==FSDK_VARS_OP){if(emit){u32 count=0;for(u32 j=0;j<FSDK_VARS;j++)if(s->vars[j].name[0]){char b[40];u32 n=0;while(s->vars[j].name[n]){b[n]=s->vars[j].name[n];n++;}b[n++]='=';fsdk_decimal(s->vars[j].value,b+n);emit(b);count++;}if(!count)emit("No variables");}return true;}
 i32 i=fsdk_find(s,w[1]);if(i<0&&op==FSDK_LET){for(u32 j=0;j<FSDK_VARS;j++)if(!s->vars[j].name[0]){i=(i32)j;break;}}
 if(i<0)return false;
 if(op==FSDK_UNSET){s->vars[i].name[0]=0;s->vars[i].value=0;return true;}
 if(op==FSDK_SWAP){i32 j=fsdk_find(s,w[2]);if(j<0)return false;i32 old=s->vars[i].value;s->vars[i].value=s->vars[j].value;s->vars[j].value=old;return true;}
 i64 old=s->vars[i].value,result=old;
 if(!(op>=FSDK_ABS&&op<=FSDK_DEC)&&!fsdk_value(s,w[2],&v))return false;
 switch(op){
 case FSDK_LET:result=v;break;
 case FSDK_ADD:result=old+v;break;
 case FSDK_SUB:result=old-v;break;
 case FSDK_MUL:result=old*(i64)v;break;
 case FSDK_DIV:if(!v)return false;result=old/v;break;
 case FSDK_MOD:if(!v)return false;result=old%v;break;
 case FSDK_MIN_OP:result=old<v?old:v;break;
 case FSDK_MAX_OP:result=old>v?old:v;break;
 case FSDK_CLAMP:{i32 hi;if(!fsdk_value(s,w[3],&hi)||v>hi)return false;result=old<v?v:old>hi?hi:old;break;}
 case FSDK_ABS:result=old<0?-old:old;break;
 case FSDK_NEG:result=-old;break;
 case FSDK_INC:result=old+1;break;
 case FSDK_DEC:result=old-1;break;
 default:return false;
 }
 if(result<FSDK_MIN||result>FSDK_MAX)return false;
 for(u32 j=0;j<w[1].n;j++)s->vars[i].name[j]=w[1].p[j];s->vars[i].name[w[1].n]=0;s->vars[i].value=(i32)result;return true;
}
/* Run one SDK command atomically. A failed bounded repeat commits nothing.
 * Only the fixed arithmetic subset can repeat; no recursion or shell calls. */
static inline i32 fsdk_exec(fsdk_state*s,const char*line,u32 len,fsdk_emit emit){
 fsdk_plan p;i32 status=fsdk_parse(line,len,&p);if(status!=1)return status;
 if(p.compare){i32 a,b;if(!fsdk_value(s,p.w[1],&a)||!fsdk_value(s,p.w[3],&b))return -1;
  bool yes=p.compare==1?a==b:p.compare==2?a!=b:p.compare==3?a<b:p.compare==4?a<=b:p.compare==5?a>b:a>=b;if(!yes)return 1;}
 fsdk_state next=*s;for(u32 i=0;i<p.repeats;i++)if(!fsdk_apply(&next,&p,emit))return -1;*s=next;return 1;
}
#endif
