#ifndef FALCON_DOWNLOAD_NAME_H
#define FALCON_DOWNLOAD_NAME_H
#include "shfs.h"
bool download_is_fapp_url(const char*);
bool download_path_for_url(const char*,bool,char[SHFS_PATH]);
#endif
