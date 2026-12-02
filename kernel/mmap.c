/* FalconBoot private firmware map. Display a bounded list; sum all
 * available memory from the complete validated firmware map. */
#include "falcon.h"
#include "../boot/falcon_boot_abi.h"
mmap_entry_t MMAP[MMAP_MAX];
i32 MMAP_N;
u64 RAM_TOTAL_BYTES;
void mmap_parse(uptr info_ptr)
{
    MMAP_N=0;RAM_TOTAL_BYTES=0;
    if(!info_ptr||info_ptr>0x100000000ULL-FALCON_BOOT_MAX_BYTES)return;
    const u8 *p=(const u8*)info_ptr;
    if(!falcon_boot_validate(p,FALCON_BOOT_MAX_BYTES))return;
    const struct falcon_boot_header *h=(const void*)p;
    for(u32 off=8;off<h->total;){
        const struct falcon_boot_tag *t=(const void*)(p+off);
        if(t->type==FALCON_BOOT_TAG_END)break;
        if(t->type==FALCON_BOOT_TAG_MEMORY){
            const struct falcon_boot_mmap*m=(const void*)t;
            for(u32 i=sizeof(*m);i<t->size;i+=sizeof(struct falcon_boot_region)){
                const struct falcon_boot_region*r=(const void*)(p+off+i);
                if(MMAP_N<MMAP_MAX){MMAP[MMAP_N++]=(mmap_entry_t){r->base,r->length,r->type};}
                if(r->type==1&&RAM_TOTAL_BYTES<=~(u64)0-r->length)RAM_TOTAL_BYTES+=r->length;
            }
        }
        off+=(t->size+7u)&~7u;
    }
}
const char *mmap_type_name(u32 t)
{
    switch (t) {
        case 1: return "available";
        case 2: return "reserved";
        case 3: return "ACPI rec";
        case 4: return "ACPI nvs";
        case 5: return "bad ram";
        default: return "unknown";
    }
}
