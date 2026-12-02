#ifndef FALCON_LARGEFS_H
#define FALCON_LARGEFS_H
#include "falcon.h"
#define LFS_MAX_BYTES 0xfffffe00u
#define LFS_SLOTS 64u
#define LFS_START 32768u
bool lfs_mount(void);
bool lfs_ready(void);
u64 lfs_free_bytes(void);
u64 lfs_retry_bytes(void);
bool lfs_exists(const char*);
bool lfs_info(u32,char*,u32*);
bool lfs_begin(const char*,u32);
bool lfs_append(const u8*,u32);
bool lfs_finish(void);
void lfs_abort(void);
i32 lfs_read_at(const char*,u32,u8*,u32);
bool lfs_verify(const char*);
#endif
