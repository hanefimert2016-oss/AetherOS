#ifndef FALCO_AVC_AAC_ABI_H
#define FALCO_AVC_AAC_ABI_H
#define FAVC_MAGIC 0x41564346u
#define FAAC_MAGIC 0x41414346u
#define FAVC_OK 0x41564f4bu
#define FAAC_OK 0x41414f4bu
#define FAVC_INPUT (768u*1024u)
#define FAAC_INPUT 96000u
#define FAVC_MAX_W 1920u
#define FAVC_MAX_H 1080u
#define FAVC_MAX_FPS 60u
#define FAVC_MAX_GOP 119u
#define FAVC_MAX_PIXELS (FAVC_MAX_W*FAVC_MAX_H)
#define FAVC_BATCH_BYTES (8u*1024u*1024u)
#define FAVC_BATCH_FRAMES 16u
/* Only larger AVC requests use the expanded disposable private arena.
 * Existing photo, MP3 and AAC IPC offsets stay unchanged. */
#define FAVC_LARGE_OUTPUT (16u*1024u*1024u)
#define FAVC_LARGE_HEAP (26u*1024u*1024u)
#define FAVC_LARGE_STACK (79u*1024u*1024u)
#define FAVC_LARGE_ARENA (80u*1024u*1024u)
#define FAVC_LARGE_HEAP_BYTES (FAVC_LARGE_STACK-FAVC_LARGE_HEAP-4096u)
#define FAAC_MAX_FRAMES 24000u
typedef struct {unsigned magic,bytes,target,w,h,frames;} favc_request;
static inline unsigned favc_count(const favc_request*r){return r->frames?r->frames:1u;}
static inline unsigned favc_batch_limit(unsigned w,unsigned h){
 if(!w||w>FAVC_MAX_W||!h||h>FAVC_MAX_H)return 0;
 unsigned n=FAVC_BATCH_BYTES/(w*h*2u);return n>FAVC_BATCH_FRAMES?FAVC_BATCH_FRAMES:n;
}
static inline int favc_large_request(const favc_request*r){return r->w>320u||r->h>180u||r->bytes>96000u;}
typedef struct {unsigned status,width,height,frames;unsigned char rgb565[FAVC_BATCH_BYTES];} favc_result;
typedef struct {unsigned magic,bytes,skip_first;} faac_request;
typedef struct {unsigned status,consumed,last_offset,frames;short pcm[FAAC_MAX_FRAMES*2u];} faac_result;
#endif
