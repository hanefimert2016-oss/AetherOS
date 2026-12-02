/* FalconOS MiniWeb/4: bounded hierarchical layout, integer CSS animation.
 * No external native code or untrusted kernel calls. */
#ifndef FALCO_MINIWEB_H
#define FALCO_MINIWEB_H
#include "falcon.h"
#define FMW_NODES 192
#define FMW_STYLES 128
#define FMW_HTML_LIMIT 65535u
#define FMW_ANIMS 16
enum {FMW_BLOCK,FMW_FLEX,FMW_GRID};
enum {FMW_START,FMW_CENTER,FMW_END,FMW_BETWEEN};
typedef struct {
    char id[32],klass[32],tag[12],text[224],onclick[192],href[224];
    char animation[32];
    u32 color,bg,duration;
    u16 font_px,width,height,basis,gap,padding;
    i16 parent;
    u8 align,hidden,button,bold,display,column,wrap,grid_cols,justify,items;
    u8 width_pct,grow,repeat,opacity;
    i16 dx,dy;
} fmw_node_t;
typedef struct {
    char name[32];
    fmw_node_t from,to;
    u8 from_mask,to_mask;
} fmw_animation_t;
typedef struct {
    fmw_node_t nodes[FMW_NODES],root;
    fmw_animation_t anims[FMW_ANIMS];
    u32 count,css_rules,js_mutations,buttons,anim_count;
    u32 page_bg,page_fg;
    char title[96];
} fmw_page_t;
typedef struct {i32 x,y,w,h,text_y,text_rows,text_cols;u8 valid;} fmw_box_t;
typedef struct {u32 fg,bg;i32 dx,dy;u8 opacity;} fmw_visual_t;
bool falco_miniweb_parse(fmw_page_t*,const char*);
bool falco_miniweb_action(fmw_page_t*,u32);
i32 fmw_layout(const fmw_page_t*,i32,fmw_box_t*);
fmw_visual_t fmw_visual(const fmw_page_t*,u32,u32);
#endif
