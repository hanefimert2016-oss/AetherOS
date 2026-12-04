#ifndef FAPP_UI_H
#define FAPP_UI_H
/* Shared, bounded declarative UI grammar for validation and native rendering.
 * Widgets read only application-local integer state. No executable expressions. */
#include "fapp_sdk.h"
#define FUI_WIDGETS 8u
enum {FUI_CARD=1,FUI_PROGRESS=2,FUI_NOTE=3,FUI_INPUT=4,FUI_CANVAS=5};
#define FUI_SHAPES 16u
typedef struct{u8 kind,x,y,a,b,color;} fui_shape;
typedef struct {u8 kind;char label[65],operand[19];i32 maximum;} fui_widget;
typedef struct {
 u8 theme,accent,layout,seen,count,inputs,canvas,shape_count;
 fui_shape shapes[FUI_SHAPES];
 char badge[30];fui_widget widgets[FUI_WIDGETS];
} fui_spec;
static inline bool fui_prefix(const char*p,u32 n,const char*s,u32 k){
 if(n<k)return false;for(u32 i=0;i<k;i++)if(p[i]!=s[i])return false;return true;
}
static inline bool fui_field(const char*p,u32 n,u32 cap){
 if(!n||n>=cap)return false;
 for(u32 i=0;i<n;i++){u8 c=(u8)p[i];if(c<32||c>126||c=='|'||c=='<'||c=='>'||c=='&'||c=='$')return false;}
 return true;
}
static inline void fui_copy(char*d,const char*p,u32 n){for(u32 i=0;i<n;i++)d[i]=p[i];d[n]=0;}
static inline u32 fui_choice(const char*p,u32 n,const char*const*choices,u32 count){
 for(u32 i=0;i<count;i++)if(fsdk_eq((fsdk_word){p,n},choices[i]))return i+1;return 0;
}
/* Fixed normalized coordinates: a rect stays wholly within its canvas,
 * a line's endpoints are within the canvas. No allocation or pointers. */
static inline bool fui_draw(fui_spec*s,const char*p,u32 n){
 if(s->shape_count>=FUI_SHAPES)return false;
 fsdk_word w[6];u32 start=0,count=0;
 for(u32 i=0;i<=n;i++)if(i==n||p[i]=='|'){if(count>=6)return false;w[count++]=(fsdk_word){p+start,i-start};start=i+1;}
 if(count!=6)return false;
 u32 kind=fsdk_eq(w[0],"rect")?1:fsdk_eq(w[0],"line")?2:0;if(!kind)return false;
 i32 q[4];for(u32 i=0;i<4;i++)if(!fsdk_int(w[i+1],&q[i])||q[i]<0||q[i]>100)return false;
 if(kind==1&&(!q[2]||!q[3]||q[0]+q[2]>100||q[1]+q[3]>100))return false;
 const char*const colors[]={"blue","teal","violet","amber","rose","white","gray"};
 u32 color=fui_choice(w[5].p,w[5].n,colors,7);if(!color)return false;
 s->shapes[s->shape_count++]=(fui_shape){(u8)kind,(u8)q[0],(u8)q[1],(u8)q[2],(u8)q[3],(u8)color};return true;
}
/* 0: legacy/other line; 1: accepted modern directive; -1: malformed. */
static inline i32 fui_parse(fui_spec*s,const char*p,u32 n){
 if(!s||!p)return -1;
 u32 key=0,off=0,kind=0;
 if(fui_prefix(p,n,"#ui:theme=",10)){key=1;off=10;}
 else if(fui_prefix(p,n,"#ui:accent=",11)){key=2;off=11;}
 else if(fui_prefix(p,n,"#ui:layout=",11)){key=4;off=11;}
 else if(fui_prefix(p,n,"#ui:badge=",10)){key=8;off=10;}
 else if(fui_prefix(p,n,"#ui:card=",9)){kind=FUI_CARD;off=9;}
 else if(fui_prefix(p,n,"#ui:progress=",13)){kind=FUI_PROGRESS;off=13;}
 else if(fui_prefix(p,n,"#ui:note=",9)){kind=FUI_NOTE;off=9;}
 else if(fui_prefix(p,n,"#ui:input=",10)){kind=FUI_INPUT;off=10;}
 else if(fui_prefix(p,n,"#ui:canvas=",11)){kind=FUI_CANVAS;off=11;}
 else if(fui_prefix(p,n,"#ui:draw=",9))return fui_draw(s,p+9,n-9)?1:-1;
 else return 0;
 if(key){
  if(s->seen&key)return -1;
  if(key==8){if(!fui_field(p+off,n-off,sizeof s->badge))return -1;fui_copy(s->badge,p+off,n-off);}
  else{
   const char*const themes[]={"system","midnight","light"};
   const char*const accents[]={"blue","teal","violet","amber","rose"};
   const char*const layouts[]={"grid","stack"};
   u32 v=key==1?fui_choice(p+off,n-off,themes,3):key==2?fui_choice(p+off,n-off,accents,5):fui_choice(p+off,n-off,layouts,2);
   if(!v)return -1;if(key==1)s->theme=(u8)v;else if(key==2)s->accent=(u8)v;else s->layout=(u8)v;
  }
  s->seen|=(u8)key;return 1;
 }
 if(s->count>=FUI_WIDGETS)return -1;
 fui_widget w={0};w.kind=(u8)kind;
 if(kind==FUI_NOTE||kind==FUI_CANVAS){
  if(!fui_field(p+off,n-off,sizeof w.label)||(kind==FUI_CANVAS&&s->canvas))return -1;fui_copy(w.label,p+off,n-off);
  if(kind==FUI_CANVAS)s->canvas=1;
 }else{
  u32 split=off;while(split<n&&p[split]!='|')split++;
  if(split==n||!fui_field(p+off,split-off,sizeof w.label))return -1;
  u32 end=split+1;while(end<n&&p[end]!='|')end++;
  u32 length=end-split-1;
  if(length>=sizeof w.operand)return -1;
  if(kind==FUI_INPUT){
   if(end!=n||s->inputs>=FSDK_TEXT_FIELDS||!fsdk_name((fsdk_word){p+split+1,length}))return -1;
   for(u32 j=0;j<s->count;j++)if(s->widgets[j].kind==FUI_INPUT&&fsdk_eq((fsdk_word){p+split+1,length},s->widgets[j].operand))return -1;
   s->inputs++;
  }else if(!fsdk_operand((fsdk_word){p+split+1,length}))return -1;
  if(kind==FUI_CARD||kind==FUI_INPUT){if(end!=n)return -1;}
  else if(end==n||!fsdk_int((fsdk_word){p+end+1,n-end-1},&w.maximum)||w.maximum<=0)return -1;
  fui_copy(w.label,p+off,split-off);fui_copy(w.operand,p+split+1,length);
 }
 s->widgets[s->count++]=w;return 1;
}
static inline bool fui_active(const fui_spec*s){return s->seen||s->count;}
static inline bool fui_complete(const fui_spec*s){return !s->shape_count||s->canvas;}
static inline bool fui_bind(const fui_spec*s,fsdk_state*state){
 if(!fui_complete(s))return false;
 for(u32 i=0;i<s->count;i++)if(s->widgets[i].kind==FUI_INPUT){const char*p=s->widgets[i].operand;u32 n=0;while(p[n])n++;if(!fsdk_text_register(state,(fsdk_word){p,n}))return false;}return true;
}
static inline bool fui_value(const fsdk_state*s,const fui_widget*w,i32*out){
 u32 n=0;while(n<sizeof w->operand&&w->operand[n])n++;
 return n&&n<sizeof w->operand&&fsdk_value(s,(fsdk_word){w->operand,n},out);
}
static inline u32 fui_percent(i32 value,i32 maximum){
 if(maximum<=0||value<=0)return 0;if(value>=maximum)return 100;
 return (u32)((i64)value*100/maximum);
}
/* At least one compact item fits a supported window. All geometry is
 * derived from the actual app content rectangle, not framebuffer size. */
typedef struct {i32 cols,rows,per_page,cell_w,cell_h;} fui_layout;
static inline fui_layout fui_grid(i32 width,i32 height,bool stack){
 i32 cols=!stack&&width>=500?2:1; i32 rows=height/82;
 if(rows<1)rows=1;if(rows>3)rows=3;
 i32 cw=(width-(cols-1)*12)/cols;
 i32 ch=(height-(rows-1)*8)/rows;if(ch>108)ch=108;
 return (fui_layout){cols,rows,cols*rows,cw,ch};
}
#endif
