/* Restricted, single-threaded native C runtime. No file or socket syscalls.
 * Pure libc/libm routines are linked statically from musl; heap and time
 * are provided entirely by this worker's private address space. */
#define _GNU_SOURCE 1
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>
#include "falco_js_abi.h"
/* Segregated free bins: allocated blocks are never scanned by malloc.
 * Physical neighbors remain linked for safe coalescing. */
typedef struct block {size_t size;struct block*next,*prev;struct block*free_next,*free_prev;unsigned free,magic;} block;
#define MAGIC 0x464a4842u
#define BINS 24u
static block*head,*bins[BINS];
static const fj_input*input=(const fj_input*)(uintptr_t)(FI_BASE+FJ_INPUT);
static size_t heap_capacity(void){return fj_native_heap_bytes();}
_Static_assert(sizeof(block)%16u==0,"heap alignment");
static unsigned bin_index(size_t n){
 unsigned i=0;for(n>>=4;n>1&&i+1<BINS;n>>=1)i++;return i;
}
static void insert_free(block*b){
 unsigned i=bin_index(b->size);b->free=1;b->free_prev=NULL;b->free_next=bins[i];
 if(b->free_next)b->free_next->free_prev=b;bins[i]=b;
}
static void unlink_free(block*b){
 unsigned i=bin_index(b->size);
 if(!b->free)abort();
 if(b->free_prev)b->free_prev->free_next=b->free_next;else bins[i]=b->free_next;
 if(b->free_next)b->free_next->free_prev=b->free_prev;
 b->free_next=b->free_prev=NULL;b->free=0;
}
static void init(void){
 if(head)return;
 head=(block*)(uintptr_t)(FI_BASE+FJ_HEAP_BASE);head->size=heap_capacity()-sizeof(block);
 head->magic=MAGIC;head->next=head->prev=NULL;insert_free(head);
}
static block*checked(void*p){
 uintptr_t v=(uintptr_t)p;
 if(v<FI_BASE+FJ_HEAP_BASE+sizeof(block)||v>=FI_BASE+FJ_HEAP_BASE+heap_capacity()||(v&15))abort();
 block*b=(block*)p-1;if(b->magic!=MAGIC||b->free)abort();return b;
}
static void split(block*b,size_t n){
 if(b->size-n<sizeof(block)+16)return;
 block*r=(block*)((char*)(b+1)+n);
 r->size=b->size-n-sizeof(block);r->magic=MAGIC;r->next=b->next;r->prev=b;
 if(r->next)r->next->prev=r;b->next=r;b->size=n;insert_free(r);
}
static void merge_next(block*b){
 block*r=b->next;if(!r||!r->free)return;
 unlink_free(r);b->size+=sizeof(block)+r->size;b->next=r->next;
 if(b->next)b->next->prev=b;r->magic=0;
}
void*malloc(size_t n){
 if(!n)n=1;size_t cap=heap_capacity();if(cap<2*sizeof(block)||n>cap-2*sizeof(block))return NULL;
 n=(n+15u)&~(size_t)15u;init();
 for(unsigned i=bin_index(n);i<BINS;i++)for(block*b=bins[i];b;b=b->free_next)if(b->size>=n){
    unlink_free(b);split(b,n);return b+1;
 }
 return NULL;
}
void free(void*p){
 if(!p)return;block*b=checked(p);merge_next(b);
 if(b->prev&&b->prev->free){block*prev=b->prev;unlink_free(prev);prev->size+=sizeof(block)+b->size;prev->next=b->next;if(prev->next)prev->next->prev=prev;b->magic=0;b=prev;}
 insert_free(b);
}
void*calloc(size_t n,size_t sz){if(sz&&n>SIZE_MAX/sz)return NULL;size_t bytes=n*sz;void*p=malloc(bytes);if(p)memset(p,0,bytes);return p;}
void*realloc(void*p,size_t n){
 if(!p)return malloc(n);if(!n){free(p);return NULL;}
 size_t cap=heap_capacity();if(cap<2*sizeof(block)||n>cap-2*sizeof(block))return NULL;n=(n+15u)&~(size_t)15u;
 block*b=checked(p);if(n<=b->size)return p;
 if(b->next&&b->next->free&&b->size+sizeof(block)+b->next->size>=n){merge_next(b);split(b,n);return p;}
 void*r=malloc(n);if(!r)return NULL;memcpy(r,p,b->size);free(p);return r;
}
size_t malloc_usable_size(void*p){return p?checked(p)->size:0;}

#ifndef FALCO_HEAP_TEST
/* Read-only 100 Hz guest monotonic clock. No pointers or new privileged
 * access are exposed to untrusted JavaScript. */
static uint64_t uptime_ms(void){
 uint64_t ticks;__asm__ volatile("int $0x80":"=a"(ticks):"a"(4ull):"memory");
 if(ticks>UINT32_MAX)return input->uptime_ms;
 return ticks*10u;
}
static uint64_t realtime_ms(void){
 uint64_t now=uptime_ms(),start=input->uptime_ms;
 return input->epoch_seconds*1000u+(now>=start?now-start:0);
}
int clock_gettime(clockid_t clock,struct timespec*t){
 if(!t)return -1;
 uint64_t ms=clock==CLOCK_REALTIME?realtime_ms():uptime_ms();
 t->tv_sec=(time_t)(ms/1000u);t->tv_nsec=(long)(ms%1000u)*1000000;
 return 0;
}
int gettimeofday(struct timeval*t,void*tz){(void)tz;if(!t)return -1;uint64_t ms=realtime_ms();t->tv_sec=(time_t)(ms/1000u);t->tv_usec=(long)(ms%1000u)*1000;return 0;}
time_t time(time_t*t){time_t v=(time_t)(realtime_ms()/1000u);if(t)*t=v;return v;}
struct tm*localtime_r(const time_t*t,struct tm*out){return gmtime_r(t,out);}
char*getenv(const char*k){(void)k;return NULL;}
int printf(const char*f,...){(void)f;return 0;}
int fprintf(FILE*p,const char*f,...){(void)p;(void)f;return 0;}
int fputs(const char*s,FILE*f){(void)s;(void)f;return 0;}
int puts(const char*s){(void)s;return 0;}
int putchar(int c){return c;}
int fputc(int c,FILE*f){(void)f;return c;}
void abort(void){__asm__ volatile("ud2");__builtin_unreachable();}
void _Exit(int n){(void)n;abort();}
void exit(int n){(void)n;abort();}
#endif
