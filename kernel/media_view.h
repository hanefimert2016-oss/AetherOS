#ifndef FALCON_MEDIA_VIEW_H
#define FALCON_MEDIA_VIEW_H
#include "falcon.h"
typedef struct {i32 x,y,w,h,left,top,right,bottom;} fmedia_rect;
/* Fit, actual pixels and 2x view. Center and clip without reading past pixels. */
static inline bool fmedia_geometry(u32 sw,u32 sh,i32 x,i32 y,i32 w,i32 h,u32 zoom,fmedia_rect*out){
 if(!out||!sw||!sh||sw>4096u||sh>4096u||w<1||h<1||w>16384||h>16384||zoom>2)return false;
 i32 dw,dh;
 if(!zoom){dw=w;dh=(i32)((u64)(u32)w*sh/sw);if(dh>h){dh=h;dw=(i32)((u64)(u32)h*sw/sh);}if(dw<1)dw=1;if(dh<1)dh=1;}
 else{dw=(i32)(sw*zoom);dh=(i32)(sh*zoom);}
 i32 dx=x+(w-dw)/2,dy=y+(h-dh)/2;
 *out=(fmedia_rect){dx,dy,dw,dh,dx>x?dx:x,dy>y?dy:y,dx+dw<x+w?dx+dw:x+w,dy+dh<y+h?dy+dh:y+h};
 return out->left<out->right&&out->top<out->bottom;
}
static inline u32 fmedia_duration(u32 frames,u32 fps){
 if(!frames||!fps||fps>120)return 0;
 u64 ms=((u64)frames*1000u+fps-1u)/fps;
 return ms>0xffffffffull?0xffffffffu:(u32)ms;
}
static inline u32 fmedia_position(u32 time,u32 duration,bool loop){
 if(!duration)return 0;return loop?time%duration:time>duration?duration:time;
}
static inline u32 fmedia_frame(u32 time,u32 frames,u32 fps,bool loop){
 u32 duration=fmedia_duration(frames,fps);if(!duration)return 0;
 u64 id=(u64)fmedia_position(time,duration,loop)*fps/1000u;
 return id>=frames?frames-1u:(u32)id;
}
#endif
