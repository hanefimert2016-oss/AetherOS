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
typedef struct block {size_t size;struct block*next,*prev;unsigned free,magic;} block;
#define MAGIC 0x464a4842u
static block*head;
static const fj_input*input=(const fj_input*)(uintptr_t)(FI_BASE+FJ_INPUT);
static void init(void){
 if(head)return;
 head=(block*)(uintptr_t)(FI_BASE+FI_WORK);
 head->size=FJ_WORK_BYTES-sizeof(block);head->free=1;head->magic=MAGIC;
 head->next=head->prev=NULL;
}
static block*checked(void*p){
 uintptr_t v=(uintptr_t)p;
 if(v<FI_BASE+FI_WORK+sizeof(block)||v>=FI_BASE+FI_WORK+FJ_WORK_BYTES||(v&15))abort();
 block*b=(block*)p-1;
 if(b->magic!=MAGIC||b->free)abort();
 return b;
}
void*malloc(size_t n){
 if(!n)n=1;if(n>FJ_WORK_BYTES-64)return NULL;
 n=(n+15u)&~(size_t)15u;init();
 for(block*b=head;b;b=b->next)if(b->free&&b->size>=n){
    if(b->size-n>=sizeof(block)+16){
      block*r=(block*)((char*)(b+1)+n);r->size=b->size-n-sizeof(block);r->free=1;r->magic=MAGIC;
      r->next=b->next;r->prev=b;if(r->next)r->next->prev=r;b->next=r;b->size=n;
    }
    b->free=0;return b+1;
 }
 return NULL;
}
static void merge(block*b){block*r=b->next;if(!r||!r->free)return;b->size+=sizeof(block)+r->size;b->next=r->next;if(b->next)b->next->prev=b;r->magic=0;}
void free(void*p){if(!p)return;block*b=checked(p);b->free=1;merge(b);if(b->prev&&b->prev->free)merge(b->prev);}
void*calloc(size_t n,size_t sz){if(sz&&n>SIZE_MAX/sz)return NULL;size_t bytes=n*sz;void*p=malloc(bytes);if(p)memset(p,0,bytes);return p;}
void*realloc(void*p,size_t n){
 if(!p)return malloc(n);if(!n){free(p);return NULL;}
 if(n>FJ_WORK_BYTES-64)return NULL;n=(n+15u)&~(size_t)15u;
 block*b=checked(p);if(n<=b->size)return p;
 /* Preserve the existing allocation when the next contiguous block suffices. */
 if(b->next&&b->next->free&&b->size+sizeof(block)+b->next->size>=n){
    merge(b);
    if(b->size-n>=sizeof(block)+16){block*r=(block*)((char*)(b+1)+n);r->size=b->size-n-sizeof(block);r->free=1;r->magic=MAGIC;r->next=b->next;r->prev=b;if(r->next)r->next->prev=r;b->next=r;b->size=n;}
    return p;
 }
 void*r=malloc(n);if(!r)return NULL;memcpy(r,p,b->size);free(p);return r;
}
size_t malloc_usable_size(void*p){return p?checked(p)->size:0;}
int clock_gettime(clockid_t clock,struct timespec*t){
 if(!t)return -1;
 if(clock==CLOCK_REALTIME){t->tv_sec=(time_t)input->epoch_seconds;t->tv_nsec=0;}
 else{t->tv_sec=(time_t)(input->uptime_ms/1000);t->tv_nsec=(long)(input->uptime_ms%1000)*1000000;}
 return 0;
}
int gettimeofday(struct timeval*t,void*tz){(void)tz;if(!t)return -1;t->tv_sec=(time_t)input->epoch_seconds;t->tv_usec=0;return 0;}
time_t time(time_t*t){time_t v=(time_t)input->epoch_seconds;if(t)*t=v;return v;}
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
