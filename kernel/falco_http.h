#ifndef FALCO_HTTP_H
#define FALCO_HTTP_H
#include "falcon.h"
#define FH_BODY (128u*1024u)
#define FH_STREAM_MAX 0xfffffe00u
#define FH_RAW (160u*1024u)
/* Larger limits are only for read-only browser navigation/resources.
 * Package, publish and OS update parsers retain FH_BODY/FH_RAW. */
#define FH_BROWSER_BODY (8u*1024u*1024u)
#define FH_BROWSER_OVERHEAD (512u*1024u)
#define FH_BROWSER_HEADERS (64u*1024u)
#define FH_FETCH_BODY (768u*1024u)
#define FH_FETCH_RAW (FH_FETCH_BODY+FH_BROWSER_HEADERS+65536u)
#define FH_MEDIA_RAW (FH_BROWSER_BODY+FH_BROWSER_OVERHEAD)
#define FH_BROWSER_RAW (FH_BROWSER_BODY+FH_BROWSER_OVERHEAD)
#define FH_URL 2048u
#define FH_PATH 1840u
enum {FH_BAD=-1,FH_MORE=0,FH_DONE=1,FH_REDIRECT=2,FH_INTERIM=3,FH_STATUS=4};
enum {FH_ERR_NONE,FH_ERR_HEADER,FH_ERR_ENCODING,FH_ERR_BODY,FH_ERR_CHUNK};
/* Conservative embedding policy retained before HTTP body normalization. */
typedef struct{char csp[2048];bool csp_seen,csp_invalid,html;u8 xfo;} fh_frame_policy;
typedef struct{u32 code,head,len,error;bool chunked,length,identity;char location[FH_URL],module_origin[224],content_type[128];bool js_mime,mime_seen,cors_seen,cors_invalid;fh_frame_policy frame;} fh_info;
typedef struct{u32 at,total,chunks,trailer_start;bool trailers,header_done;} fh_progress;
/* The caller resets state and info after an informational response. */
i32 fh_browser_progress(const char*,u32,fh_info*,fh_progress*);
i32 fh_fetch_progress(const char*,u32,fh_info*,fh_progress*);
bool fh_fetch_finish(char*,u32*,u32,const fh_info*,bool);
i32 fh_headers(const char*,u32,fh_info*);
i32 fh_parse(const char*,u32,fh_info*);
i32 fh_browser_headers(const char*,u32,fh_info*);
bool fh_module_allowed(const fh_info*,const char*,bool);
bool fh_frame_parent_allowed(const fh_frame_policy*,const char*,const char*);
bool fh_frame_child_allowed(const fh_frame_policy*,const char*,const char*);
bool native_https_frame_policy(fh_frame_policy*);
bool fh_classic_script_allowed(const fh_frame_policy*,const char*,const char*);
bool fh_same_host_redirect(const char*,const char*,char*,u32);
bool native_https_classic_get(const char*,const char*,char*,u32,char*,u32);
i32 fh_browser_parse(const char*,u32,fh_info*);
bool fh_browser_finish(char*,u32*,u32,const fh_info*);
bool fh_browser_finish_tls_close(char*,u32*,u32,bool);
i32 fh_parse_expected(const char*,u32,fh_info*,u32);
bool fh_finish(char*,u32*,u32,const fh_info*);
/* Browser-only close framing requires an authenticated TLS close_notify.
 * Never use this path for package or update bodies. */
bool fh_finish_tls_close(char*,u32*,u32,bool);
bool fh_split(const char*,char*,char*);
bool fh_resolve(const char*,const char*,char*,u32);
bool fh_search_url(const char*,char*,u32);
enum {FH_MEDIA_MP4=1,FH_MEDIA_MP3,FH_MEDIA_WAV,FH_MEDIA_AAC,FH_MEDIA_FVID,FH_MEDIA_VIDEO_AUTO,FH_MEDIA_AUDIO_AUTO};
u32 fh_media_kind(const char*);
bool fh_youtube_host(const char*);
bool fh_youtube_watch_url(const char*,char*,u32);
#endif
