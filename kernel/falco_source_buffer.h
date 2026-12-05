#ifndef FALCO_SOURCE_BUFFER_H
#define FALCO_SOURCE_BUFFER_H
#include "falcon.h"
#include "../workers/falco_avc_aac_abi.h"
#define FMS_VIDEO 1u
#define FMS_AUDIO 2u
#define FMS_MAX_SAMPLES 16384u
#define FMS_MAX_BYTES (8u*1024u*1024u)
#define FMS_SEPARATE_BYTES (FMS_MAX_BYTES/2u)
typedef struct {u32 offset,size,duration;u64 pts;u8 sync;} fms_sample;
typedef struct {
 u8 *data;u32 cap,used,parsed,kind,track,scale,def_duration,def_size,def_flags,sequence;
 u32 count,w,h,aac_index,channels,config_size,first_playable;
 bool classic;
 u64 end_ticks;bool initialized,seen_ftyp,failed,ended,has_time;
 u8 config[2048];fms_sample samples[FMS_MAX_SAMPLES];
} fms_source;
void fms_init(fms_source*,u8*,u32,u32);
bool fms_append(fms_source*,const u8*,u32);
bool fms_end(fms_source*);
/* Complete immutable MP4 file, either standard sample tables or fragments. */
bool fms_open_file(fms_source*,u32);
u64 fms_us(const fms_source*,u64);
bool fms_at(const fms_source*,u64,u32*);
/* Seek to an AAC sample boundary, excluding encoder priming. */
bool fms_audio_seek(const fms_source*,u64,u32*,u64*);
bool fms_video_range(const fms_source*,u32,u32,u8*,u32,u32*,u32*);
bool fms_video_group(const fms_source*,u32,u8*,u32,u32*,u32*);
bool fms_audio_group(const fms_source*,u32,u32,u8*,u32,u32*,u32*);
void fms_remove_before(fms_source*,u64);
#endif
