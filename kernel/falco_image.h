#ifndef FALCO_IMAGE_H
#define FALCO_IMAGE_H
#include "falcon.h"
#include "../workers/falco_image_abi.h"
bool falco_image_signature(const u8*,u32);
void falco_image_reset(void);
void falco_image_select(u32);
void falco_image_clear_all(void);
i32 falco_image_load(const u8*,u32,u16*,u16*);
void falco_image_paint(i32,i32,i32,i32,i32,i32,i32,i32,i32,u8);
#endif
