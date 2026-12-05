#ifndef FALCO_JS_ABI_H
#define FALCO_JS_ABI_H
#include "falco_image_abi.h"
#define FJ_SOURCE_MAX (256u*1024u)
#define FJ_NODES 3072u
#define FJ_TEXT (3u*1024u*1024u)
#define FJ_TLS (FI_WORK-4096u)
#define FJ_OK 0x464a534fu
#define FJ_NEED_MODULE 0x464a4d4fu
#define FJ_NEED_FETCH 0x464a4654u
#define FJ_FETCH_MAX 8u
#define FJ_FETCH_POOL (1536u*1024u)
#define FJ_CONTENT_TYPE 128u
#define FJ_FAILED 0x464a4641u
/* Fixed read-only IPC followed by a RAM-sized private heap and guarded stack. */
#define FJ_MIB (1024u*1024u)
#define FJ_INPUT FI_WORK
#define FJ_OUTPUT (20u*FJ_MIB)
#define FJ_HEAP_BASE (24u*FJ_MIB)
#define FJ_HEAP_CONFIG (FJ_TLS+2048u)
#define FJ_MIN_WORK_BYTES (48u*FJ_MIB)
#define FJ_MAX_WORK_BYTES (384u*FJ_MIB)
#define FJ_STACK_FOR(heap) (FJ_HEAP_BASE+(heap)+FJ_MIB)
#define FJ_ARENA_FOR(heap) (FJ_STACK_FOR(heap)+FJ_MIB)
#define FJ_MAX_ARENA FJ_ARENA_FOR(FJ_MAX_WORK_BYTES)
#define FJ_MEMORY_LIMIT(heap) ((heap)-(heap)/16u-FJ_MIB)
static inline int fj_valid_heap(unsigned bytes){
    return bytes>=FJ_MIN_WORK_BYTES&&bytes<=FJ_MAX_WORK_BYTES&&!(bytes%(2u*FJ_MIB));
}
/* Reserve at least 32 MiB of contiguous free space when possible. Larger
 * module graphs get larger tiers; tiny scripts avoid needless RAM wipes. */
static inline unsigned fj_select_heap(unsigned long long available,unsigned source_bytes){
    const unsigned tiers[]={384u,256u,192u,128u,96u,64u,48u};
    unsigned wanted=source_bytes>=3u*FJ_MIB?384u:source_bytes>=FJ_MIB?256u:128u;
    for(unsigned i=0;i<sizeof tiers/sizeof tiers[0];i++){
        unsigned heap=tiers[i]*FJ_MIB;
        if(tiers[i]<=wanted&&available>=FJ_ARENA_FOR(heap)+(tiers[i]==48u?0u:32u*FJ_MIB))return heap;
    }
    return 0;
}
#ifdef FALCO_JS_NATIVE
static inline unsigned fj_native_heap_bytes(void){
    unsigned bytes=*(const volatile unsigned*)(FI_BASE+FJ_HEAP_CONFIG);
    return fj_valid_heap(bytes)?bytes:0;
}
#endif
#define FJ_DETAIL 768u
#define FJ_MODULES 120u
#define FJ_MODULE_URL 2048u
/* Kernel-owned verified source staging is distinct from the private JS heap.
 * Keep it within FalconBoot's existing 192 MiB kernel reservation. */
#define FJ_MODULE_POOL (8u*1024u*1024u)
#define FJ_IMPORT_MAP (64u*1024u)
#define FJ_ATTR 384u
#define FJ_INLINE_STYLE 384u
#define FJ_STYLE_POOL (256u*1024u)
#define FJ_MEDIA_TRACK (768u*1024u)
#define FJ_ROOT_ATTR 512u
#define FJ_HEAD_META 32u
#define FJ_META_ATTR 384u
#define FJ_DATA_SCRIPTS 32u
#define FJ_DATA_ATTR 512u
#define FJ_DATA_POOL (256u*1024u)
#define FJ_COOKIE 4096u
/* Parent reference: 0=head, 1=body, >=2=native node index+2.
 * before is the first subsequent native index in document order. */
typedef struct {unsigned offset,size,parent_ref,before;char attrs[FJ_DATA_ATTR];} fj_data_script;
typedef struct {unsigned offset,size;char url[FJ_MODULE_URL];} fj_module;
typedef struct {int x,y,w,h;unsigned valid,clip;unsigned pad_top,pad_right,pad_bottom,pad_left,color,bg,font_px,opacity,display,position,inline_run;} fj_rect;
typedef struct {unsigned offset,size,status;char url[FJ_MODULE_URL],content_type[FJ_CONTENT_TYPE];} fj_fetch;
typedef struct {char id[32],klass[256],tag[32],text[224];int parent;unsigned char hidden,removed;} fj_node;
typedef struct {unsigned count;fj_node nodes[FJ_NODES];} fj_page;
typedef struct {
    unsigned size,module,module_count,pool_used,external_root,import_map_size,viewport,viewport_height,meta_count,data_count,data_used,fetch_count,fetch_used,current_script; /* 1-based descriptor in data_scripts; zero for modules. */
    unsigned long long epoch_seconds,uptime_ms;
    fj_page page;char source[FJ_SOURCE_MAX];
    char root[FJ_MODULE_URL],document_url[FJ_MODULE_URL];
    char import_map[FJ_IMPORT_MAP],attrs[FJ_NODES][FJ_ATTR],root_attrs[3][FJ_ROOT_ATTR],meta_attrs[FJ_HEAD_META][FJ_META_ATTR];
    fj_data_script data_scripts[FJ_DATA_SCRIPTS];char data_pool[FJ_DATA_POOL],cookie[FJ_COOKIE];
    fj_fetch fetches[FJ_FETCH_MAX];unsigned char fetch_pool[FJ_FETCH_POOL];
    char inline_styles[FJ_NODES][FJ_INLINE_STYLE];
    fj_rect rects[FJ_NODES];
    fj_module modules[FJ_MODULES];
    char pool[FJ_MODULE_POOL];
} fj_input;
typedef struct {unsigned status,failure,fetch_pending;char missing[FJ_MODULE_URL],detail[FJ_DETAIL],cookie[FJ_COOKIE];fj_page page;unsigned style_used,style_off[FJ_NODES];char style_pool[FJ_STYLE_POOL];unsigned media_video_size,media_audio_size;unsigned char media_video[FJ_MEDIA_TRACK],media_audio[FJ_MEDIA_TRACK];} fj_output;
#endif
