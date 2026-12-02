#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../boot/falcon_boot_abi.h"
int main(void){
 _Alignas(8) unsigned char b[256]={0};
 struct falcon_boot_header*h=(void*)b;
 struct falcon_boot_fb*f=(void*)(b+8);
 struct falcon_boot_mmap*m=(void*)(b+48);
 struct falcon_boot_region*r=(void*)(b+64);
 struct falcon_boot_tag*end=(void*)(b+88);
 *h=(struct falcon_boot_header){96,FALCON_BOOT_ABI_VERSION};
 *f=(struct falcon_boot_fb){.tag={FALCON_BOOT_TAG_FB,40},.addr=0xe0000000,.pitch=4096,.width=1024,.height=768,.bpp=32,.format=1,.red_shift=16,.red_bits=8,.green_shift=8,.green_bits=8,.blue_bits=8};
 *m=(struct falcon_boot_mmap){{FALCON_BOOT_TAG_MEMORY,40},24,0};
 *r=(struct falcon_boot_region){0x100000,0x1000000,1,0};
 *end=(struct falcon_boot_tag){0,8};
 assert(falcon_boot_validate(b,sizeof b));
 assert(!falcon_boot_validate(b,95));
 h->version=0;assert(!falcon_boot_validate(b,sizeof b));h->version=1;
 f->tag.type=8;assert(!falcon_boot_validate(b,sizeof b));f->tag.type=FALCON_BOOT_TAG_FB;
 f->pitch=16;assert(!falcon_boot_validate(b,sizeof b));f->pitch=4096;
 f->addr=0xfffff000;assert(!falcon_boot_validate(b,sizeof b));f->addr=0xe0000000;
 m->entry_size=0;assert(!falcon_boot_validate(b,sizeof b));m->entry_size=24;
 r->length=0;assert(!falcon_boot_validate(b,sizeof b));r->length=0x1000000;
 end->size=0;assert(!falcon_boot_validate(b,sizeof b));end->size=8;
 h->total=104;assert(!falcon_boot_validate(b,sizeof b));h->total=96;
 assert(falcon_boot_validate(b,sizeof b));
 puts("PASS: FalconBoot private ABI and malformed handoff rejection");
 return 0;
}
