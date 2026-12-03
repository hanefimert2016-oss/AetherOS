#ifndef FALCO_JS_ABI_H
#define FALCO_JS_ABI_H
#include "falco_image_abi.h"
#define FJ_SOURCE_MAX (256u*1024u)
#define FJ_NODES 2048u
#define FJ_TEXT (3u*1024u*1024u)
#define FJ_TLS (FI_WORK-4096u)
#define FJ_OK 0x464a534fu
#define FJ_NEED_MODULE 0x464a4d4fu
#define FJ_FAILED 0x464a4641u
#define FJ_ARENA (32u*1024u*1024u)
#define FJ_WORK_BYTES (13u*1024u*1024u)
#define FJ_INPUT (FI_WORK+FJ_WORK_BYTES)
#define FJ_OUTPUT (28u*1024u*1024u)
#define FJ_STACK (31u*1024u*1024u)
#define FJ_DETAIL 256u
#define FJ_MODULES 64u
#define FJ_MODULE_URL 2048u
#define FJ_MODULE_POOL (8u*1024u*1024u)
typedef struct {unsigned offset,size;char url[FJ_MODULE_URL];} fj_module;
typedef struct {char id[32],klass[128],tag[12],text[224];int parent;unsigned char hidden;} fj_node;
typedef struct {unsigned count;fj_node nodes[FJ_NODES];} fj_page;
typedef struct {
    unsigned size,module,module_count,pool_used,external_root;
    unsigned long long epoch_seconds,uptime_ms;
    fj_page page;char source[FJ_SOURCE_MAX];
    char root[FJ_MODULE_URL];
    fj_module modules[FJ_MODULES];
    char pool[FJ_MODULE_POOL];
} fj_input;
typedef struct {unsigned status,failure;char missing[FJ_MODULE_URL],detail[FJ_DETAIL];fj_page page;} fj_output;
#endif
