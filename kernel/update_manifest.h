#ifndef FALCON_UPDATE_MANIFEST_H
#define FALCON_UPDATE_MANIFEST_H
#include "falcon.h"
typedef struct {char version[25],tag[29],asset[48],sha[65];u32 bytes;} fos_manifest;
bool fos_parse(const char*,u32,u8,fos_manifest*);
#endif
