#ifndef FALCON_WINPACK_H
#define FALCON_WINPACK_H
#include "falcon.h"
#define FEXE_HEADER 128u
#define FEXE_TRAILER 32u
typedef struct {u32 machine,entry,sections,subsystem;bool x64;} pe_info_t;
typedef i32 (*winpack_read_fn)(void*,u32,u8*,u32);
typedef bool (*winpack_write_fn)(void*,const u8*,u32);
bool winpack_pe(winpack_read_fn,void*,u32,pe_info_t*);
bool winpack_create(winpack_read_fn,void*,u32,const char*,winpack_write_fn,void*);
bool winpack_verify(winpack_read_fn,void*,u32,pe_info_t*);
#endif
