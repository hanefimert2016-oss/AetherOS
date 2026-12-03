#ifndef FALCO_JS_ABI_H
#define FALCO_JS_ABI_H
#include "falco_image_abi.h"
#define FJ_SOURCE_MAX (256u*1024u)
#define FJ_NODES 2048u
#define FJ_TEXT (3u*1024u*1024u)
#define FJ_TLS (FI_WORK-4096u)
#define FJ_OK 0x464a534fu
#define FJ_NEED_MODULE 0x464a4d4fu
#define FJ_NEED_FETCH 0x464a4654u
#define FJ_FETCH_MAX 8u
#define FJ_FETCH_POOL (512u*1024u)
#define FJ_CONTENT_TYPE 128u
#define FJ_FAILED 0x464a4641u
#define FJ_ARENA (68u*1024u*1024u)
#define FJ_WORK_BYTES (48u*1024u*1024u)
#define FJ_INPUT (FI_WORK+FJ_WORK_BYTES)
#define FJ_OUTPUT (64u*1024u*1024u)
#define FJ_STACK (67u*1024u*1024u)
#define FJ_DETAIL 768u
#define FJ_MODULES 120u
#define FJ_MODULE_URL 2048u
/* Kernel-owned verified source staging is distinct from the private JS heap.
 * Keep it within FalconBoot's existing 192 MiB kernel reservation. */
#define FJ_MODULE_POOL (8u*1024u*1024u)
#define FJ_IMPORT_MAP (64u*1024u)
#define FJ_ATTR 128u
#define FJ_ROOT_ATTR 512u
#define FJ_HEAD_META 32u
#define FJ_META_ATTR 384u
#define FJ_DATA_SCRIPTS 32u
#define FJ_DATA_ATTR 512u
#define FJ_DATA_POOL (256u*1024u)
#define FJ_COOKIE 4096u
typedef struct {unsigned offset,size;char attrs[FJ_DATA_ATTR];} fj_data_script;
typedef struct {unsigned offset,size;char url[FJ_MODULE_URL];} fj_module;
typedef struct {int x,y,w,h;unsigned valid,clip;unsigned pad_top,pad_right,pad_bottom,pad_left,color,bg,font_px,opacity,display,position,inline_run;} fj_rect;
typedef struct {unsigned offset,size,status;char url[FJ_MODULE_URL],content_type[FJ_CONTENT_TYPE];} fj_fetch;
typedef struct {char id[32],klass[128],tag[12],text[224];int parent;unsigned char hidden,removed;} fj_node;
typedef struct {unsigned count;fj_node nodes[FJ_NODES];} fj_page;
typedef struct {
    unsigned size,module,module_count,pool_used,external_root,import_map_size,viewport,viewport_height,meta_count,data_count,data_used,fetch_count,fetch_used;
    unsigned long long epoch_seconds,uptime_ms;
    fj_page page;char source[FJ_SOURCE_MAX];
    char root[FJ_MODULE_URL],document_url[FJ_MODULE_URL];
    char import_map[FJ_IMPORT_MAP],attrs[FJ_NODES][FJ_ATTR],root_attrs[3][FJ_ROOT_ATTR],meta_attrs[FJ_HEAD_META][FJ_META_ATTR];
    fj_data_script data_scripts[FJ_DATA_SCRIPTS];char data_pool[FJ_DATA_POOL],cookie[FJ_COOKIE];
    fj_fetch fetches[FJ_FETCH_MAX];unsigned char fetch_pool[FJ_FETCH_POOL];
    fj_rect rects[FJ_NODES];
    fj_module modules[FJ_MODULES];
    char pool[FJ_MODULE_POOL];
} fj_input;
typedef struct {unsigned status,failure,fetch_pending;char missing[FJ_MODULE_URL],detail[FJ_DETAIL],cookie[FJ_COOKIE];fj_page page;} fj_output;
#endif
