/* Exercise the actual private heap allocator with guarded host mappings. */
#define _GNU_SOURCE 1
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include "falco_js_abi.h"
void*fj_test_malloc(size_t);void*fj_test_calloc(size_t,size_t);void*fj_test_realloc(void*,size_t);void fj_test_free(void*);size_t fj_test_usable_size(void*);
static void*map_region(unsigned offset,size_t bytes){
    void*address=(void*)(uintptr_t)(FI_BASE+offset);
    void*p=mmap(address,bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    assert(p==address);return p;
}
int main(void){
    _Static_assert(sizeof(fj_input)<=FJ_OUTPUT-FJ_INPUT-4096u,"input overlaps output");
    _Static_assert(sizeof(fj_output)<=FJ_HEAP_BASE-FJ_OUTPUT-4096u,"output overlaps heap");
    _Static_assert(FI_BASE+FJ_MAX_ARENA<=0x40000000ull,"arena crosses first page directory");
    assert(fj_select_heap(FJ_ARENA_FOR(48u*FJ_MIB)-1ull,0)==0);
    assert(fj_select_heap(FJ_ARENA_FOR(48u*FJ_MIB),0)==48u*FJ_MIB);
    assert(fj_select_heap(FJ_ARENA_FOR(128u*FJ_MIB)+32ull*FJ_MIB,0)==128u*FJ_MIB);
    assert(fj_select_heap(FJ_ARENA_FOR(256u*FJ_MIB)+32ull*FJ_MIB,2u*FJ_MIB)==256u*FJ_MIB);
    assert(fj_select_heap(480ull*FJ_MIB,4u*FJ_MIB)==384u*FJ_MIB);
    assert(FJ_MEMORY_LIMIT(48u*FJ_MIB)==44u*FJ_MIB);
    assert(FJ_MEMORY_LIMIT(128u*FJ_MIB)==119u*FJ_MIB);
    assert(FJ_MEMORY_LIMIT(384u*FJ_MIB)==359u*FJ_MIB);
    assert(!fj_valid_heap(47u*FJ_MIB)&&!fj_valid_heap(385u*FJ_MIB));
    unsigned heap=128u*FJ_MIB;
    map_region(FJ_TLS,4096);map_region(FJ_HEAP_BASE,heap);
    *(unsigned*)(uintptr_t)(FI_BASE+FJ_HEAP_CONFIG)=heap;
    unsigned char*a=fj_test_malloc(96u*FJ_MIB),*b=fj_test_calloc(16u*FJ_MIB,1);
    assert(a&&b&&a[0]==0&&b[0]==0&&b[16u*FJ_MIB-1]==0);
    memset(a,0x35,96u*FJ_MIB);assert(a[96u*FJ_MIB-1]==0x35);
    assert(fj_test_malloc(32u*FJ_MIB)==NULL);
    fj_test_free(b);a=fj_test_realloc(a,112u*FJ_MIB);
    assert(a&&a[0]==0x35&&a[96u*FJ_MIB-1]==0x35&&fj_test_usable_size(a)>=112u*FJ_MIB);
    fj_test_free(a);void*c=fj_test_malloc(124u*FJ_MIB);assert(c);fj_test_free(c);
    puts("PASS adaptive arena selection, original fallback, nonoverlapping IPC, 96 MiB native allocator, OOM and coalescing");
    return 0;
}
