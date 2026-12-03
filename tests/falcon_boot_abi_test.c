#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../boot/falcon_boot_abi.h"
int main(void){
 _Alignas(8) unsigned char b[512]={0};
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
 struct falcon_boot_power *p=(void*)(b+88);
 *p=(struct falcon_boot_power){{FALCON_BOOT_TAG_POWER,16},1,FALCON_POWER_ACPI|FALCON_POWER_BAT_HINT};
 *(struct falcon_boot_tag*)(b+104)=(struct falcon_boot_tag){0,8};
 h->total=112;assert(falcon_boot_validate(b,sizeof b));
 p->version=2;assert(!falcon_boot_validate(b,sizeof b));p->version=1;
 p->flags=16;assert(!falcon_boot_validate(b,sizeof b));
 p->flags=FALCON_POWER_BAT_HINT;assert(!falcon_boot_validate(b,sizeof b));
 const unsigned char aml[]={8,'_','H','I','D',0x0c,0x41,0xd0,0x0c,0x0a,8,'_','H','I','D',0x0d,'P','N','P','0','C','0','9',0};
 assert(falcon_power_aml_hints(aml,sizeof aml)==(FALCON_POWER_BAT_HINT|FALCON_POWER_EC_HINT));
 assert(falcon_power_aml_hints(aml,9)==0);
 assert(falcon_power_aml_hints(aml,sizeof aml-1)==FALCON_POWER_BAT_HINT);
 assert(falcon_power_aml_hints(0,100)==0);
 p->flags=FALCON_POWER_ACPI;
 struct falcon_boot_devices*d=(void*)(b+104);
 *d=(struct falcon_boot_devices){.tag={FALCON_BOOT_TAG_DEVICES,sizeof *d},.version=1,.count=1,.hda_flags=3,.hda_gcap=0x1101,.hda_states=1};
 d->disk[0]=(struct falcon_boot_disk){512ULL*2000000,512,FALCON_DISK_NVME,0,1};
 *(struct falcon_boot_tag*)(b+104+sizeof *d)=(struct falcon_boot_tag){0,8};
 h->total=112+sizeof *d;assert(falcon_boot_validate(b,sizeof b));
 d->disk[0].block=513;assert(!falcon_boot_validate(b,sizeof b));d->disk[0].block=512;
 d->count=9;assert(!falcon_boot_validate(b,sizeof b));d->count=1;
 d->hda_flags=2;assert(!falcon_boot_validate(b,sizeof b));
 puts("PASS: FalconBoot ABI, storage/HDA observations and malformed handoff rejection");
 return 0;
}
