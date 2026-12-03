#ifndef FALCO_JS_ABI_H
#define FALCO_JS_ABI_H
#include "falco_image_abi.h"
#define FJ_SOURCE_MAX (128u*1024u)
#define FJ_NODES 2048u
#define FJ_TEXT (3u*1024u*1024u)
#define FJ_TLS (FI_WORK-4096u)
#define FJ_OK 0x464a534fu
typedef struct {char id[32],klass[128],tag[12],text[224];unsigned char hidden;} fj_node;
typedef struct {unsigned count;fj_node nodes[FJ_NODES];} fj_page;
typedef struct {unsigned size,module;unsigned long long epoch_seconds,uptime_ms;fj_page page;char source[FJ_SOURCE_MAX];} fj_input;
typedef struct {unsigned status;fj_page page;} fj_output;
#endif
