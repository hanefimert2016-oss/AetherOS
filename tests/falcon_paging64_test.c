#include <assert.h>
#include <stdio.h>
#include "../boot/falcon_uefi/paging64.h"
static _Alignas(4096) uint64_t arena[FALCON_PT_PAGES*512u];
static uint64_t lookup(struct falcon_pt64*p,uint64_t a){
    uint64_t e=p->arena[(a>>39)&511u];
    if(!(e&1))return 0;
    uint64_t*pdpt=p->arena+((e&FALCON_PT_ADDR)-p->physical)/8u;
    e=pdpt[(a>>30)&511u];if(!(e&1))return 0;
    uint64_t*pd=p->arena+((e&FALCON_PT_ADDR)-p->physical)/8u;
    return pd[(a>>21)&511u];
}
int main(void){
    struct falcon_pt64 p;
    assert(falcon_pt_init(&p,arena,0x100000,FALCON_PT_PAGES,FALCON_PT_CANON_END));
    assert(lookup(&p,0x02000000)==0x02000083ULL);
    assert(lookup(&p,0xfffff000)==0xffe00083ULL);
    assert(p.used==6);
    /* A real boundary crossing: 4 GiB and 1 GiB PDPT regions. */
    assert(falcon_pt_identity(&p,0xfffff000,8192));
    assert(lookup(&p,0x100000000ULL)==0x100000083ULL);
    assert(falcon_pt_identity(&p,0x13ffff000ULL,8192));
    assert(lookup(&p,0x13ffff000ULL)==0x13fe00083ULL);
    assert(lookup(&p,0x140000000ULL)==0x140000083ULL);
    /* Crossing a PML4 boundary must allocate a new PDPT, not alias low RAM. */
    assert(falcon_pt_identity(&p,0x7ffffff000ULL,8192));
    assert(lookup(&p,0x7ffffff000ULL)==0x7fffe00083ULL);
    assert(lookup(&p,0x8000000000ULL)==0x8000000083ULL);
    assert(lookup(&p,0x02000000)==0x02000083ULL);
    unsigned used=p.used;
    assert(falcon_pt_identity(&p,0x100000000ULL,4096)&&p.used==used);
    assert(!falcon_pt_identity(&p,FALCON_PT_CANON_END,1));
    assert(!falcon_pt_identity(&p,FALCON_PT_CANON_END-1,2));
    assert(!falcon_pt_identity(&p,0xffffffffffffffffULL,2));
    assert(!falcon_pt_identity(&p,0,0));
    assert(falcon_pt_init(&p,arena,0x100000,6,0x1000000000ULL));
    assert(!falcon_pt_identity(&p,0x100000000ULL,4096));
    puts("PASS: full-width identity mapping across 4GiB, PDPT and PML4 boundaries");
    return 0;
}
