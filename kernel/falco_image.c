#include "falco_image.h"
bool falco_image_signature(const u8*p,u32 n){
    return p&&n>=12&&((p[0]==137&&p[1]=='P'&&p[2]=='N'&&p[3]=='G')||
        (p[0]==255&&p[1]==216&&p[2]==255)||
        (p[0]=='R'&&p[1]=='I'&&p[2]=='F'&&p[3]=='F'&&p[8]=='W'&&p[9]=='E'&&p[10]=='B'&&p[11]=='P'));
}
#ifdef FALCON_IMAGE_WORKER
#define SLOTS 4
static struct {u32 w,h,pixels[FI_PIXELS];} banks[4][SLOTS];
static u32 counts[4],bank;
#define cache (banks[bank])
#define used (counts[bank])
void falco_image_select(u32 slot){if(slot<4)bank=slot;}
void falco_image_clear_all(void){k_explicit_bzero(banks,sizeof banks);k_memset(counts,0,sizeof counts);bank=0;}
extern bool falco_image_decode_isolated(const u8*,u32,u32*,u32*,u32*);
void falco_image_reset(void){k_explicit_bzero(cache,sizeof cache);used=0;}
i32 falco_image_load(const u8*p,u32 n,u16*w,u16*h){
    if(used>=SLOTS||!w||!h||!falco_image_signature(p,n)||n>FI_INPUT_MAX)return -1;
    if(!falco_image_decode_isolated(p,n,cache[used].pixels,&cache[used].w,&cache[used].h))return -1;
    *w=(u16)cache[used].w;*h=(u16)cache[used].h;return (i32)used++;
}
void falco_image_paint(i32 slot,i32 x,i32 y,i32 w,i32 h,i32 l,i32 t,i32 r,i32 b,u8 opacity){
    if(slot<0||(u32)slot>=used||w<1||h<1||!opacity)return;
    if(l<x)l=x;if(t<y)t=y;if(r>x+w)r=x+w;if(b>y+h)b=y+h;
    for(i32 yy=t;yy<b;yy++){
        u32 sy=(u32)((u64)(yy-y)*cache[slot].h/(u32)h);
        for(i32 xx=l;xx<r;xx++){
            u32 sx=(u32)((u64)(xx-x)*cache[slot].w/(u32)w);
            u32 color=cache[slot].pixels[sy*cache[slot].w+sx];
            u8 a=(u8)((color>>24)*opacity/255u);
            if(a==255)gfx_pixel(xx,yy,color&0xffffffu);
            else if(a)gfx_pixel_a(xx,yy,color&0xffffffu,a);
        }
    }
}
#else
void falco_image_select(u32 slot){(void)slot;}
void falco_image_clear_all(void){}
void falco_image_reset(void){}
i32 falco_image_load(const u8*p,u32 n,u16*w,u16*h){(void)p;(void)n;(void)w;(void)h;return -1;}
void falco_image_paint(i32 slot,i32 x,i32 y,i32 w,i32 h,i32 l,i32 t,i32 r,i32 b,u8 opacity){(void)slot;(void)x;(void)y;(void)w;(void)h;(void)l;(void)t;(void)r;(void)b;(void)opacity;}
#endif
