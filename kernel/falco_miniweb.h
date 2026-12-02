/* Falco MiniWeb/3: bounded HTML/CSS/JS subset, no arbitrary JS execution.
 * Only literals and explicitly allowlisted DOM mutations are evaluated.
 * Browser layout is native FalconOS framebuffer, not a host screenshot. */
#ifndef FALCO_MINIWEB_H
#define FALCO_MINIWEB_H
#include "falcon.h"
#define FMW_NODES 192
#define FMW_STYLES 128
#define FMW_HTML_LIMIT 65535u
typedef struct {
    char id[32],klass[32],tag[12],text[224],onclick[192],href[224];
    u32 color,bg;
    u16 font_px;
    u8 align,hidden,button,bold;
} fmw_node_t;
typedef struct {
    fmw_node_t nodes[FMW_NODES];
    u32 count,css_rules,js_mutations,buttons;
    u32 page_bg,page_fg;
    char title[96];
} fmw_page_t;
bool falco_miniweb_parse(fmw_page_t *page,const char *html);
bool falco_miniweb_action(fmw_page_t *page,u32 button_index);
#endif
