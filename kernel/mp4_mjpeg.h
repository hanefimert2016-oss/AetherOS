#ifndef FALCON_MP4_MJPEG_H
#define FALCON_MP4_MJPEG_H
#include "falcon.h"
#include "../workers/falco_avc_aac_abi.h"
#define FMP4_MAX_SAMPLES 16384u
#define FMP4_MAX_AVC_SAMPLE (512u*1024u)
#define FMP4_MAX_JPEG 96000u
typedef bool (*fmp4_read_fn)(void*,u32,u8*,u32);
typedef struct{u32 at,bytes;} fmp4_sample;
#define FMP4_MJPEG 1u
#define FMP4_AVC 2u
typedef struct{u32 w,h,fps,count,codec,config_size;u8 config[2048],sync[FMP4_MAX_SAMPLES];fmp4_sample sample[FMP4_MAX_SAMPLES];} fmp4_movie;
bool fmp4_avc_range(const fmp4_movie*,fmp4_read_fn,void*,u32,u32,u8*,u32,u32*,u32*);
bool fmp4_avc_group(const fmp4_movie*,fmp4_read_fn,void*,u32,u8*,u32,u32*,u32*);
bool fmp4_parse(fmp4_read_fn,void*,u32,fmp4_movie*);
#endif
