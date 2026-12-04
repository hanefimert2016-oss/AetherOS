/* FalconOS MiniWeb/4: bounded hierarchical layout, integer CSS animation.
 * No external native code or untrusted kernel calls. */
#ifndef FALCO_MINIWEB_H
#define FALCO_MINIWEB_H
#include "falcon.h"
#define FMW_NODES 6144
#define FMW_STYLES 65535u
#define FMW_CSS_POOL (12u*1024u*1024u)
#define FMW_DEPTH 80u
#define FMW_HTML_LIMIT (8u*1024u*1024u+1u)
#define FMW_RESOURCE_LIMIT (4u*1024u*1024u)
#define FMW_RESOURCE_TOTAL (64u*1024u*1024u)
#define FMW_RESOURCES 256u
#define FMW_SCRIPTS 96u
#define FMW_SCRIPT_LIMIT (256u*1024u)
#define FMW_JS_FUEL 16384u
#define FMW_ANIMS 16
#define FMW_JS_VARS 64
#define FMW_JS_FUNCS 32
#define FMW_JS_CODE 1024
enum {FJS_INT,FJS_STRING,FJS_NODE,FJS_BOOL,FJS_NULL};
typedef struct {i32 n;u8 type;char s[224];} fmw_js_value_t;
typedef struct {char name[32];fmw_js_value_t value;u8 constant;} fmw_js_var_t;
typedef struct {char name[32],body[FMW_JS_CODE];u16 length;} fmw_js_func_t;
enum {FMW_BLOCK,FMW_FLEX,FMW_GRID};
enum {FMW_START,FMW_CENTER,FMW_END,FMW_BETWEEN};
enum {FMW_STATIC,FMW_RELATIVE,FMW_ABSOLUTE,FMW_FIXED};
enum {FMW_TOP,FMW_RIGHT,FMW_BOTTOM,FMW_LEFT};
#define FMW_SVG_PATHS 3
#define FMW_SVG_POINTS 40
#define FMW_GRID_TRACKS 12
/* A fixed minimum (px or basis-point percentage) and an optional fr weight. */
typedef struct {u16 base,fr;u8 percent;} fmw_grid_track_t;
typedef struct {i16 x[FMW_SVG_POINTS],y[FMW_SVG_POINTS];u32 color;u8 count,opacity;} fmw_svg_path_t;
typedef struct {
    char id[32],klass[256],tag[32],text[224],onclick[192],href[224];
    char animation[32],listener[32],image_src[224];
    u16 image_width,image_height;
    i16 image_slot;
    u32 color,bg,duration,bg_end,stroke_color,inherited_color;
    u16 max_width,radius,margin_top,margin_bottom,margin_x;
    u8 gradient,stroke,auto_center,bg_alpha,bg_end_alpha,inline_run,svg_count;
    u16 svg_width,svg_height;
    i16 svg_x,svg_y;
    fmw_svg_path_t svg[FMW_SVG_PATHS];
    u16 font_px,line_height_pct,width,height,min_height,basis,gap,padding;
    i16 parent;
    u8 align,hidden,button,bold,display,column,wrap,grid_cols,justify,items;
    u8 details_closed,details_suppressed,js_removed;
    u8 width_pct,grow,repeat,opacity;
    u8 grid_explicit,grid_auto,grid_span,grid_start;
    fmw_grid_track_t grid_tracks[FMW_GRID_TRACKS];
    u16 pad[4],margin_left,margin_right,aspect_milli;
    u8 pos,offset_set,offset_pct,height_unit,clip,ignore_pointer,margin_auto_left,margin_auto_right,radius_pct;
    i16 offset[4],z_index;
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
    u32 count,css_rules,js_mutations,buttons,anim_count,resources_loaded,resources_failed;
    u32 page_bg,page_fg;
    fmw_js_var_t vars[FMW_JS_VARS];
    fmw_js_func_t funcs[FMW_JS_FUNCS];
    u32 var_count,func_count,js_errors,resource_bytes,limits_hit;
    u32 node_limits,depth_limits,css_limits,script_limits,resource_limits;
    u32 css_failed,script_failed,module_scripts,module_loaded,module_dependencies;
    char title[96];
} fmw_page_t;
typedef struct {i32 x,y,w,h,text_y,text_rows,text_cols;u8 valid;} fmw_box_t;
typedef struct {u32 fg,bg;i32 dx,dy;u8 opacity;} fmw_visual_t;
typedef i32 (*fmw_resource_fn)(void*,const char*,bool,char*,u32);
bool falco_miniweb_parse_with_resources(fmw_page_t*,const char*,fmw_resource_fn,void*);
bool falco_miniweb_parse_viewport(fmw_page_t*,const char*,fmw_resource_fn,void*,u32);
bool falco_miniweb_parse(fmw_page_t*,const char*);
void fmw_set_work_hook(bool (*hook)(void));
bool falco_miniweb_action(fmw_page_t*,u32);
#ifdef FALCON_QUICKJS_WORKER
void fmw_quickjs_set_viewport_height(u32);
void fmw_quickjs_set_current_script(const char*,u32,u32);
void fmw_quickjs_clear_media(void);
bool fmw_quickjs_media(const char*,const u8**,u32*,const u8**,u32*);
void fmw_quickjs_set_document(const char*,u32,const char*,const char*,const char*,u32,u32);
void fmw_quickjs_set_data_scripts(const char*const*,const u32*,const char*,const u32*,const u32*,u32);
bool fmw_quickjs_run(fmw_page_t*,const char*,u32);
/* Generated content has no executable handlers or automatic network loads. */
bool fmw_js_append_render_node(fmw_page_t*,i32,const char*,const char*,const char*,const char*,bool);
bool fmw_quickjs_module(fmw_page_t*,const char*,u32);
typedef i32 (*fmw_module_resource_fn)(void*,const char*,char*,u32);
/* -2 means the stricter classic path is not applicable; -1 is failure. */
typedef i32 (*fmw_classic_resource_fn)(void*,const char*,char*,u32,char*,u32);
void fmw_quickjs_set_classic_loader(fmw_classic_resource_fn);
void fmw_quickjs_set_classic_script(bool);
void fmw_set_module_loader(fmw_module_resource_fn,void*,const char*);
bool fmw_quickjs_graph(fmw_page_t*,const char*,const char*,const char*,u32,const char*,fmw_module_resource_fn,void*,bool);
bool fmw_quickjs_graph_batch(fmw_page_t*,const char*,const char (*)[1024],const char (*)[256],u32,fmw_module_resource_fn,void*);
#endif
u32 fmw_js_run(fmw_page_t*,const char*,u32);
bool fmw_js_click(fmw_page_t*,u32);
bool fmw_dom_set(fmw_page_t*,u32,const char*,const char*);
/* These apply only to the current document during its synchronous parse. */
const char*fmw_render_inline(const fmw_page_t*,u32);
bool fmw_render_hidden(const fmw_page_t*,u32);
bool fmw_render_update(fmw_page_t*,u32,const char*,const char*,bool,const char*);
bool fmw_render_restyle(fmw_page_t*);
i32 fmw_selector_score(const fmw_page_t*,i32,const char*);
i32 fmw_layout(const fmw_page_t*,i32,fmw_box_t*);
i32 fmw_layout_viewport(const fmw_page_t*,i32,i32,fmw_box_t*);
void fmw_paint_order(const fmw_page_t*,u16*);
void fmw_set_text_measure(i32 (*measure)(const char*,i32));
i32 fmw_measure_text(const char*,i32);
i32 fmw_text_line_px(const char*,u32,i32,i32,char*,u32,u32*);
i32 fmw_corner_inset(i32,i32,i32);
bool fmw_svg_contains(const fmw_svg_path_t*,i32,i32);
fmw_visual_t fmw_visual(const fmw_page_t*,u32,u32);
u32 fmw_bg_color(u32,u32,u32,u32);
i32 fmw_text_line(const char*,u32,i32,char*,u32,u32*);
#endif
