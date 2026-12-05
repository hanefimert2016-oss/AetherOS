/* Wuffs 0.4 alpha decoder. The library is linked ONLY in a CPL3 binary. */
#include "falco_image_abi.h"
#include "falco_mp3_decode.h"
#include "falco_avc_aac_abi.h"
int falco_avc_decode(const favc_request*,const unsigned char*,favc_result*);
int falco_aac_decode(const faac_request*,const unsigned char*,faac_result*);
#define WUFFS_IMPLEMENTATION
#define WUFFS_CONFIG__STATIC_FUNCTIONS
#define WUFFS_CONFIG__AVOID_CPU_ARCH
#define WUFFS_CONFIG__MODULES
#define WUFFS_CONFIG__MODULE__BASE
#define WUFFS_CONFIG__MODULE__ADLER32
#define WUFFS_CONFIG__MODULE__CRC32
#define WUFFS_CONFIG__MODULE__DEFLATE
#define WUFFS_CONFIG__MODULE__ZLIB
#define WUFFS_CONFIG__MODULE__PNG
#define WUFFS_CONFIG__MODULE__JPEG
#define WUFFS_CONFIG__MODULE__VP8
#define WUFFS_CONFIG__MODULE__WEBP
#define WUFFS_CONFIG__DST_PIXEL_FORMAT__ENABLE_ALLOWLIST
#define WUFFS_CONFIG__DST_PIXEL_FORMAT__ALLOW_BGRA_NONPREMUL
#include "wuffs-v0.4.c"

static union {
    wuffs_png__decoder png;
    wuffs_jpeg__decoder jpeg;
    wuffs_webp__decoder webp;
} decoder;

static int decode(const fi_input*in,fi_output*out,uint8_t*work){
    out->status=0;out->width=out->height=0;
    if(in->size<12||in->size>FI_INPUT_MAX)return 0;
    const uint8_t*p=in->bytes;
    wuffs_base__image_decoder*d=0;wuffs_base__status st;
    if(p[0]==137&&!memcmp(p+1,"PNG\r\n\x1a\n",7)){
        st=wuffs_png__decoder__initialize(&decoder.png,sizeof decoder.png,WUFFS_VERSION,WUFFS_INITIALIZE__DEFAULT_OPTIONS);
        if(st.repr)return 0;
        d=wuffs_png__decoder__upcast_as__wuffs_base__image_decoder(&decoder.png);
    }else if(p[0]==255&&p[1]==216&&p[2]==255){
        st=wuffs_jpeg__decoder__initialize(&decoder.jpeg,sizeof decoder.jpeg,WUFFS_VERSION,WUFFS_INITIALIZE__DEFAULT_OPTIONS);
        if(st.repr)return 0;
        d=wuffs_jpeg__decoder__upcast_as__wuffs_base__image_decoder(&decoder.jpeg);
    }else if(!memcmp(p,"RIFF",4)&&!memcmp(p+8,"WEBP",4)){
        st=wuffs_webp__decoder__initialize(&decoder.webp,sizeof decoder.webp,WUFFS_VERSION,WUFFS_INITIALIZE__DEFAULT_OPTIONS);
        if(st.repr)return 0;
        d=wuffs_webp__decoder__upcast_as__wuffs_base__image_decoder(&decoder.webp);
    }else return 0;
    wuffs_base__io_buffer src={0};
    src.data=wuffs_base__make_slice_u8((uint8_t*)in->bytes,in->size);
    src.meta.wi=in->size;src.meta.closed=true;
    wuffs_base__image_config ic={0};
    st=wuffs_base__image_decoder__decode_image_config(d,&ic,&src);
    if(st.repr)return 0;
    unsigned w=wuffs_base__pixel_config__width(&ic.pixcfg),h=wuffs_base__pixel_config__height(&ic.pixcfg);
    if(!w||!h||w>FI_DIM||h>FI_DIM)return 0;
    uint64_t need=wuffs_base__image_decoder__workbuf_len(d).max_incl;
    if(need>FI_WORK_BYTES)return 0;
    wuffs_base__pixel_config__set(&ic.pixcfg,WUFFS_BASE__PIXEL_FORMAT__BGRA_NONPREMUL,WUFFS_BASE__PIXEL_SUBSAMPLING__NONE,w,h);
    wuffs_base__pixel_buffer pb={0};
    st=wuffs_base__pixel_buffer__set_from_slice(&pb,&ic.pixcfg,wuffs_base__make_slice_u8((uint8_t*)out->pixels,(size_t)w*h*4));
    if(st.repr)return 0;
    memset(out->pixels,0,(size_t)w*h*4);
    st=wuffs_base__image_decoder__decode_frame(d,&pb,&src,WUFFS_BASE__PIXEL_BLEND__SRC,wuffs_base__make_slice_u8(work,(size_t)need),NULL);
    if(st.repr)return 0;
    out->width=w;out->height=h;out->status=FI_OK;return 1;
}
#ifdef FALCO_IMAGE_HOST_TEST
#include <stdio.h>
static fi_input in;
static fi_output out;
static uint8_t work[FI_WORK_BYTES];
int main(int argc,char**argv){
    if(argc!=3)return 2;
    FILE*f=fopen(argv[1],"rb");if(!f)return 2;
    in.size=(unsigned)fread(in.bytes,1,sizeof in.bytes,f);int extra=fgetc(f);fclose(f);
    if(extra!=EOF)return 1;
    if(!decode(&in,&out,work))return 1;
    f=fopen(argv[2],"wb");if(!f)return 2;
    int ok=fwrite(&out.width,4,1,f)==1&&fwrite(&out.height,4,1,f)==1&&fwrite(out.pixels,4,(size_t)out.width*out.height,f)==(size_t)out.width*out.height;
    return fclose(f)||!ok?2:0;
}
#else
/* No libc syscalls, file handles or network. Allocation helpers are unused
 * because every decoder/work/pixel buffer is caller-owned. */
void*memcpy(void*d,const void*s,size_t n){uint8_t*a=d;const uint8_t*b=s;while(n--)*a++=*b++;return d;}
void*memmove(void*d,const void*s,size_t n){uint8_t*a=d;const uint8_t*b=s;if((uintptr_t)a<(uintptr_t)b){for(size_t i=0;i<n;i++)a[i]=b[i];}else while(n--){a[n]=b[n];}return d;}
void*memset(void*d,int v,size_t n){uint8_t*a=d;while(n--)*a++=(uint8_t)v;return d;}
int memcmp(const void*a,const void*b,size_t n){const uint8_t*x=a,*y=b;for(size_t i=0;i<n;i++)if(x[i]!=y[i])return (int)x[i]-y[i];return 0;}
size_t strlen(const char*s){size_t n=0;while(s[n])n++;return n;}
/* Codec-only bounded heap in the disposable worker arena. */
typedef struct heap_block {size_t bytes;struct heap_block*next,*prev;unsigned free,magic;} heap_block;
static heap_block*heap;
static unsigned heap_offset=FI_WORK,heap_bytes=FI_WORK_BYTES;
void abort(void);
static void heap_init(void){if(heap)return;heap=(void*)(uintptr_t)(FI_BASE+heap_offset);heap->bytes=heap_bytes-sizeof *heap;heap->next=heap->prev=0;heap->free=1;heap->magic=0x48454150u;}
void*malloc(size_t n){
 if(!n)n=1;if(n>heap_bytes-64)return NULL;n=(n+15u)&~(size_t)15u;heap_init();
 for(heap_block*b=heap;b;b=b->next)if(b->free&&b->bytes>=n){
  if(b->bytes-n>=sizeof *b+16){heap_block*r=(void*)((char*)(b+1)+n);r->bytes=b->bytes-n-sizeof *r;r->free=1;r->magic=0x48454150u;r->prev=b;r->next=b->next;if(r->next)r->next->prev=r;b->next=r;b->bytes=n;}
  b->free=0;return b+1;
 }return NULL;
}
static heap_block*heap_check(void*p){uintptr_t v=(uintptr_t)p;if(v<FI_BASE+heap_offset+sizeof(heap_block)||v>=FI_BASE+heap_offset+heap_bytes||(v&15u))abort();heap_block*b=(heap_block*)p-1;if(b->magic!=0x48454150u||b->free)abort();return b;}
static void merge(heap_block*b){heap_block*r=b->next;if(!r||!r->free)return;b->bytes+=sizeof *r+r->bytes;b->next=r->next;if(b->next)b->next->prev=b;r->magic=0;}
void free(void*p){if(!p)return;heap_block*b=heap_check(p);b->free=1;merge(b);if(b->prev&&b->prev->free)merge(b->prev);}
void*calloc(size_t a,size_t b){if(b&&a>SIZE_MAX/b)return NULL;size_t n=a*b;void*p=malloc(n);if(p)memset(p,0,n);return p;}
void*realloc(void*p,size_t n){if(!p)return malloc(n);if(!n){free(p);return NULL;}heap_block*b=heap_check(p);if(n<=b->bytes)return p;void*q=malloc(n);if(!q)return NULL;memcpy(q,p,b->bytes);free(p);return q;}
void abort(void){__asm__ volatile("ud2");__builtin_unreachable();}
__attribute__((section(".text.entry"),used,noreturn)) void falco_image_entry(void){
    const fm3_request*r=(const fm3_request*)(uintptr_t)(FI_BASE+FI_INPUT);
    if(r->magic==FM3_MAGIC)falco_mp3_decode(r,(const uint8_t*)(r+1),(fm3_result*)(uintptr_t)(FI_BASE+FI_OUTPUT));
    else if(r->magic==FAVC_MAGIC){
        const favc_request*q=(const void*)r;unsigned output=FI_OUTPUT;
        if(favc_large_request(q)){heap_offset=FAVC_LARGE_HEAP;heap_bytes=FAVC_LARGE_HEAP_BYTES;output=FAVC_LARGE_OUTPUT;}
        falco_avc_decode(q,(const uint8_t*)(q+1),(favc_result*)(uintptr_t)(FI_BASE+output));
    }
    else if(r->magic==FAAC_MAGIC){const faac_request*q=(const void*)r;falco_aac_decode(q,(const uint8_t*)(q+1),(faac_result*)(uintptr_t)(FI_BASE+FI_OUTPUT));}
    else decode((const fi_input*)(uintptr_t)(FI_BASE+FI_INPUT),(fi_output*)(uintptr_t)(FI_BASE+FI_OUTPUT),(uint8_t*)(uintptr_t)(FI_BASE+FI_WORK));
    __asm__ volatile("mov $2,%%eax; int $0x80; ud2":::"rax","memory");
    __builtin_unreachable();
}
#endif
