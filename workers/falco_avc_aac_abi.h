#ifndef FALCO_AVC_AAC_ABI_H
#define FALCO_AVC_AAC_ABI_H
#define FAVC_MAGIC 0x41564346u
#define FAAC_MAGIC 0x41414346u
#define FAVC_OK 0x41564f4bu
#define FAAC_OK 0x41414f4bu
#define FAVC_INPUT 96000u
#define FAVC_MAX_PIXELS (320u*180u)
#define FAAC_MAX_FRAMES 24000u
typedef struct {unsigned magic,bytes,target,w,h;} favc_request;
typedef struct {unsigned status,width,height;unsigned char rgb565[FAVC_MAX_PIXELS*2u];} favc_result;
typedef struct {unsigned magic,bytes,skip_first;} faac_request;
typedef struct {unsigned status,consumed,last_offset,frames;short pcm[FAAC_MAX_FRAMES*2u];} faac_result;
#endif
