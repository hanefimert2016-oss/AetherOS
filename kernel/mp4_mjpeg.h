#ifndef FALCON_MP4_MJPEG_H
#define FALCON_MP4_MJPEG_H
#include "falcon.h"
#define FMP4_MAX_SAMPLES 4096u
#define FMP4_MAX_JPEG 96000u
typedef bool (*fmp4_read_fn)(void*,u32,u8*,u32);
typedef struct{u32 at,bytes;} fmp4_sample;
typedef struct{u32 w,h,fps,count;fmp4_sample sample[FMP4_MAX_SAMPLES];} fmp4_movie;
bool fmp4_parse(fmp4_read_fn,void*,u32,fmp4_movie*);
#endif
