#ifndef FALCON_PAGING64_H
#define FALCON_PAGING64_H
#include <stdint.h>
/* Four-level x86-64 identity mappings. The table arena is low physical
 * memory; leaf addresses are full-width physical addresses. Keep the
 * original first six pages for native Wi-Fi MMIO admission. */
#define FALCON_PT_PAGES 16u
#define FALCON_PT_PAGE 4096u
#define FALCON_PT_HUGE 0x200000ULL
#define FALCON_PT_LOW_END 0x100000000ULL
#define FALCON_PT_CANON_END 0x800000000000ULL
#define FALCON_PT_ADDR 0x000ffffffffff000ULL
struct falcon_pt64 {
    uint64_t *arena;
    uint64_t physical,limit;
    unsigned capacity,used;
};
static inline int falcon_pt_init(struct falcon_pt64 *p,uint64_t *arena,
                                 uint64_t phys,unsigned capacity,uint64_t limit){
    if(!p||!arena||!phys||(phys&4095u)||capacity<6||capacity>64||
       phys>=FALCON_PT_LOW_END||
       (uint64_t)capacity*4096u>FALCON_PT_LOW_END-phys||
       limit<FALCON_PT_LOW_END||limit>FALCON_PT_CANON_END)return 0;
    p->arena=arena;p->physical=phys;p->capacity=capacity;p->used=6;p->limit=limit;
    for(unsigned j=0;j<capacity*512u;j++)arena[j]=0;
    arena[0]=(phys+4096u)|3u;
    for(unsigned i=0;i<4;i++){
        arena[512+i]=(phys+(2u+i)*4096u)|3u;
        uint64_t *pd=arena+(2u+i)*512u;
        for(unsigned j=0;j<512;j++)pd[j]=((uint64_t)(i*512u+j)*FALCON_PT_HUGE)|0x83u;
    }
    return 1;
}
static inline uint64_t *falcon_pt_child(struct falcon_pt64*p,uint64_t*entry){
    if(!*entry){
        if(p->used>=p->capacity)return 0;
        *entry=(p->physical+(uint64_t)p->used*4096u)|3u;
        p->used++;
    }
    if((*entry&~FALCON_PT_ADDR)!=3u)return 0;
    uint64_t a=*entry&FALCON_PT_ADDR;
    if(a<p->physical||a-p->physical>=(uint64_t)p->used*4096u)return 0;
    return p->arena+(a-p->physical)/8u;
}
static inline int falcon_pt_identity(struct falcon_pt64*p,uint64_t start,uint64_t bytes){
    if(!p||!bytes||start>=p->limit||bytes>p->limit-start)return 0;
    uint64_t a=start&~(FALCON_PT_HUGE-1u);
    uint64_t end=(start+bytes-1u)&~(FALCON_PT_HUGE-1u);
    for(;;a+=FALCON_PT_HUGE){
        uint64_t*pdpt=falcon_pt_child(p,&p->arena[(a>>39)&511u]);
        if(!pdpt)return 0;
        uint64_t*pd=falcon_pt_child(p,&pdpt[(a>>30)&511u]);
        if(!pd)return 0;
        uint64_t *leaf=&pd[(a>>21)&511u];
        if(*leaf&&*leaf!=(a|0x83u))return 0;
        *leaf=a|0x83u;
        if(a==end)return 1;
    }
}
#endif
