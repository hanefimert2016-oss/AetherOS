/* FalconBoot/1: FalconOS-owned UEFI x86_64 bootloader.
 * No GRUB/Limine/shim. Boots the fixed-address ELF-derived kernel image,
 * constructs FalconBoot private GOP/RAM descriptors, exits firmware,
 * installs private identity page tables and jumps into native long_start.
 * Experimental QEMU OVMF only. Do not install on physical disks.
 */
#include "uefi.h"
#include "wifi_probe.h"
#include "../falcon_boot_abi.h"
/* Clang may emit memory intrinsics for aggregate initialization even in
 * freestanding EFI code. Provide the runtime locally; volatile stores
 * prevent the compiler from recursively lowering this loop to memset. */
void *memset(void *dst,int value,__SIZE_TYPE__ count){
    volatile unsigned char *p=dst;
    while(count--)*p++=(unsigned char)value;
    return dst;
}
void *memcpy(void *dst,const void *src,__SIZE_TYPE__ count){
    volatile unsigned char *d=dst;
    const volatile unsigned char *s=src;
    while(count--)*d++=*s++;
    return dst;
}
static struct falcon_wifi_boot_record wifi_boot_record;
#ifndef FALCON_KERNEL_BYTES
#error "Pass FALCON_KERNEL_BYTES"
#endif
#ifndef FALCON_KERNEL_ENTRY
#error "Pass FALCON_KERNEL_ENTRY"
#endif
#ifndef FALCON_KERNEL_CRC32
#error "Pass FALCON_KERNEL_CRC32"
#endif
#define KBASE 0x02000000ULL
#define KSIZE (64ULL*1024*1024)
#define BOOTINFO_LEN FALCON_BOOT_MAX_BYTES
#define MAPBUF_LEN 65536ULL
typedef STATUS (*HANDLE_PROTOCOL)(HANDLE,const GUID*,void**);
typedef STATUS (*LOCATE_PROTOCOL)(const GUID*,void*,void**);
typedef STATUS (*ALLOCATE_PAGES)(uint32_t,uint32_t,uint64_t,uint64_t*);
typedef STATUS (*GET_MEMORY_MAP)(uint64_t*,MEMDESC*,uint64_t*,uint64_t*,uint32_t*);
typedef STATUS (*EXIT_BOOT_SERVICES)(HANDLE,uint64_t);
typedef STATUS (*OPEN_VOLUME)(FS*,FILEP**);
typedef STATUS (*OPEN_FILE)(FILEP*,FILEP**,const CHAR16*,uint64_t,uint64_t);
typedef STATUS (*READ_FILE)(FILEP*,uint64_t*,void*);
typedef STATUS (*CLOSE_FILE)(FILEP*);
typedef STATUS (*QUERY_MODE)(GOP*,uint32_t,uint64_t*,GOPINFO**);
typedef STATUS (*SET_MODE)(GOP*,uint32_t);
typedef STATUS (*FREE_POOL)(void*);
typedef STATUS (*STALL)(uint64_t);
extern void falcon_jump_to_kernel(uint64_t,uint64_t,uint64_t,uint64_t);
static ST*st;static BS*bs;static GOP*gop;
static uint64_t framebuffer,pgtable,stack,info_addr,map_addr;
static uint32_t width,height,pitch,mbpos;static uint8_t*bootinfo;
static void out(uint16_t p,uint8_t b){__asm__ volatile("outb %0,%1"::"a"(b),"Nd"(p));}
static void trace(const char*s){for(;*s;s++)out(0xe9,(uint8_t)*s);}
static void cp(void*d,const void*s,uint64_t n){uint8_t*a=d;const uint8_t*b=s;for(uint64_t i=0;i<n;i++)a[i]=b[i];}
static void clear(void*d,uint64_t n){uint8_t*a=d;for(uint64_t i=0;i<n;i++)a[i]=0;}
static uint32_t pad8(uint32_t n){return (n+7u)&~7u;}
static void w32(void*p,uint32_t n){cp(p,&n,4);}
static void w64(void*p,uint64_t n){cp(p,&n,8);}
static uint8_t*make_tag(uint32_t type,uint32_t len){
    uint32_t end=mbpos+pad8(len);
    if(end+8>BOOTINFO_LEN)return 0;
    uint8_t*p=bootinfo+mbpos;clear(p,pad8(len));
    w32(p,type);w32(p+4,len);mbpos=end;return p;
}
static uint64_t pages(uint64_t base,uint64_t size,int anywhere){
    ALLOCATE_PAGES f=EFI_FN(bs,2,ALLOCATE_PAGES);
    uint64_t at=anywhere?0xffffffffULL:base;
    uint64_t count=(size+4095u)/4096u;
    if(!count||f(anywhere?1u:2u,2u,count,&at)!=0)return 0;
    return at>=0x100000000ULL||count*4096u>0x100000000ULL-at?0:at;
}
static const uint8_t FONT[][6]={
{65,0x7e,0x11,0x11,0x11,0x7e},{66,0x7f,0x49,0x49,0x49,0x36},
{67,0x3e,0x41,0x41,0x41,0x22},{68,0x7f,0x41,0x41,0x22,0x1c},
{69,0x7f,0x49,0x49,0x49,0x41},{70,0x7f,0x09,0x09,0x09,0x01},
{71,0x3e,0x41,0x49,0x49,0x7a},{72,0x7f,0x08,0x08,0x08,0x7f},
{73,0x41,0x41,0x7f,0x41,0x41},{76,0x7f,0x40,0x40,0x40,0x40},
{77,0x7f,0x02,0x0c,0x02,0x7f},{78,0x7f,0x04,0x08,0x10,0x7f},
{79,0x3e,0x41,0x41,0x41,0x3e},{82,0x7f,0x09,0x19,0x29,0x46},
{83,0x46,0x49,0x49,0x49,0x31},{84,0x01,0x01,0x7f,0x01,0x01},
{85,0x3f,0x40,0x40,0x40,0x3f},{86,0x1f,0x20,0x40,0x20,0x1f},
{50,0x62,0x51,0x49,0x49,0x46},{89,0x03,0x04,0x78,0x04,0x03},
{46,0,0x40,0x40,0,0},
{45,0x08,0x08,0x08,0x08,0x08},{47,0x20,0x10,0x08,0x04,0x02},
{74,0x20,0x40,0x41,0x3f,1},{75,0x7f,8,0x14,0x22,0x41},
{81,0x3e,0x41,0x51,0x21,0x5e},{87,0x3f,0x40,0x38,0x40,0x3f},
{88,0x63,0x14,8,0x14,0x63},{90,0x61,0x51,0x49,0x45,0x43},
{48,0x3e,0x45,0x49,0x51,0x3e},{49,0,0x42,0x7f,0x40,0},
{51,0x22,0x41,0x49,0x49,0x36},{52,0x18,0x14,0x12,0x7f,0x10},
{53,0x27,0x45,0x45,0x45,0x39},{54,0x3e,0x49,0x49,0x49,0x32},
{55,1,0x71,9,5,3},{56,0x36,0x49,0x49,0x49,0x36},
{57,0x26,0x49,0x49,0x49,0x3e},{58,0,0x36,0x36,0,0},
{32,0,0,0,0,0}
};
static void box(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint32_t c){
    uint32_t*fb=(uint32_t*)(uintptr_t)framebuffer;
    for(uint32_t yy=y;yy<y+h&&yy<height;yy++){
        uint64_t at=((uint64_t)yy*pitch)/4u;
        for(uint32_t xx=x;xx<x+w&&xx<width;xx++)fb[at+xx]=c;
    }
}
static void label(uint32_t x,uint32_t y,const char*s,uint32_t scale,uint32_t color){
    for(;*s;s++){
        uint8_t ch=(uint8_t)*s;
        if(ch>='a'&&ch<='z')ch-=32;
        const uint8_t*g=FONT[sizeof(FONT)/sizeof(FONT[0])-1]+1;
        for(uint32_t i=0;i<sizeof(FONT)/sizeof(FONT[0]);i++)
            if(FONT[i][0]==ch){g=FONT[i]+1;break;}
        for(uint32_t col=0;col<5;col++)
            for(uint32_t row=0;row<7;row++)
                if(g[col]&(1u<<row))
                    box(x+col*scale,y+row*scale,scale,scale,color);
        x+=6*scale;
    }
}
static void paint_loader(void){
    uint32_t w=width,h=height;
    for(uint32_t y=0;y<h;y++){
        uint32_t c=((4u+y*16u/h)<<16)|((15u+y*20u/h)<<8)|(36u+y*29u/h);
        box(0,y,w,1,c);
    }
    uint32_t cx=w/2,cy=h/2;
    uint32_t z=w>=1920?5u:3u;
    label(cx-11*6*z/2,cy-90,"FALCONOS V2",z,0xeff6ff);
    label(cx-7*6*3/2,cy-20,"V2 BETA",3,0x70dffa);
    label(cx-21*6*2/2,cy+60,"FALCONBOOT UEFI LOADER",2,0xb0cce7);
    box(cx-205,cy+115,410,4,0x315e8a);
    box(cx-205,cy+115,1,4,0x60d5f5);
}
/* Direct framebuffer stage markers: independent of firmware console and PIT. */
static void stage(unsigned step,const char*name,int error){
    trace("FALCONBOOT STAGE ");trace(name);trace("\n");
    uint32_t cx=width/2,cy=height/2;
    box(cx-205,cy+115,410,5,0x315e8a);
    box(cx-205,cy+115,step>10?410:step*41,5,error?0xf16d6d:0x60d5f5);
    box(0,cy+133,width,57,0x102742);
    uint32_t len=0;while(name[len])len++;
    label(cx-len*6u,cy+148,name,2,error?0xffb0a0:0xd7e7fa);
}
typedef struct {uint16_t scan,unicode;} INPUT_KEY;
typedef struct {void*reset,*read,*wait;} TEXT_INPUT;
typedef STATUS (*READ_KEY)(TEXT_INPUT*,INPUT_KEY*);
static int wifi_opt_in(void){
    TEXT_INPUT*in=(TEXT_INPUT*)st->in;
    if(!in||!in->read)return 0;
    stage(5,"PRESS W FOR WIFI PROBE",0);
    for(unsigned i=0;i<30;i++){
        INPUT_KEY k;k.scan=0;k.unicode=0;
        if(!((READ_KEY)in->read)(in,&k)){
            if(k.unicode=='w'||k.unicode=='W')return 1;
            if(k.unicode==13||k.scan==0x17)return 0;
        }
        ((STALL)bs->f[28])(100000u);
    }
    return 0;
}
static STATUS fail_screen(unsigned step,const char*message){
    stage(step,message,1);
    ((STALL)bs->f[28])(10000000u);
    return 0x8000000000000001ULL;
}
static int select_video(void){
    LOCATE_PROTOCOL locate=EFI_FN(bs,37,LOCATE_PROTOCOL);
    if(locate(&ID_GOP,0,(void**)&gop)||!gop||!gop->mode)return 0;
    uint32_t chosen=0xffffffffu,best=0;
    for(uint32_t i=0;i<gop->mode->max;i++){
        uint64_t size=0;GOPINFO *inf=0;
        if(((QUERY_MODE)gop->query)(gop,i,&size,&inf)||!inf)continue;
        uint32_t w=inf->width,h=inf->height,score=0;
        if(inf->pixel_format==1 && w>=1024 && h>=768 && w<=2560 && h<=1440)
            score=w*h+(w==1920&&h==1080?5000000u:0u);
        if(score>best){best=score;chosen=i;}
        ((FREE_POOL)bs->f[6])(inf);
    }
    if(chosen==0xffffffffu || ((SET_MODE)gop->set)(gop,chosen))return 0;
    GOPMODE*m=gop->mode;
    if(!m->info||m->info->pixel_format!=1||!m->base||m->base>=0x100000000ULL||
       m->info->width<1024||m->info->width>2560||m->info->height<768||m->info->height>1440||
       m->info->scanline<m->info->width||m->info->scanline>0x3fffffffu)return 0;
    framebuffer=m->base;width=m->info->width;height=m->info->height;
    pitch=m->info->scanline*4u;
    if((uint64_t)pitch*height>0x100000000ULL-framebuffer||(uint64_t)pitch*height>m->size)return 0;
    return 1;
}
/* Accidental corruption detection, not cryptographic authentication. */
static uint32_t crc32(const uint8_t*p,uint64_t n){
 uint32_t c=0xffffffffu;
 while(n--){c^=*p++;for(unsigned i=0;i<8;i++)c=(c>>1)^(0xedb88320u&(0u-(c&1u)));}
 return ~c;
}
static int load_image(HANDLE image){
    stage(1,"01 OPEN KERNEL",0);
    HANDLE_PROTOCOL hp=EFI_FN(bs,16,HANDLE_PROTOCOL);
    LOADED *li=0;FS*fs=0;FILEP*root=0,*file=0;
    if(hp(image,&ID_LOADED,(void**)&li)||!li)return 0;
    uint64_t image_base=(uint64_t)(uintptr_t)li->image_base;
    if(!image_base||image_base>=0x100000000ULL||!li->image_size||li->image_size>0x100000000ULL-image_base)return 0;
    if(hp(li->device,&ID_FS,(void**)&fs)||!fs)return 0;
    if(((OPEN_VOLUME)fs->open_volume)(fs,&root)||!root)return 0;
    static const CHAR16 path[]=L"\\FALCONOS\\KERNEL.BIN";
    if(((OPEN_FILE)root->open)(root,&file,path,1,0)||!file){
        ((CLOSE_FILE)root->close)(root);return 0;
    }
    int ok=0;
    stage(2,"02 RESERVE RAM",0);
    if(FALCON_KERNEL_BYTES>0&&FALCON_KERNEL_BYTES<=KSIZE&&
       FALCON_KERNEL_ENTRY>=KBASE&&FALCON_KERNEL_ENTRY-KBASE<FALCON_KERNEL_BYTES&&pages(KBASE,KSIZE,0)==KBASE){
        clear((void*)(uintptr_t)KBASE,KSIZE);
        stage(3,"03 READ KERNEL",0);
        uint64_t n=FALCON_KERNEL_BYTES;
        ok=(((READ_FILE)file->read)(file,&n,(void*)(uintptr_t)KBASE)==0 &&
            n==FALCON_KERNEL_BYTES);
        if(ok){stage(4,"04 VERIFY KERNEL",0);uint8_t extra;uint64_t tail=1;ok=(((READ_FILE)file->read)(file,&tail,&extra)==0&&tail==0&&
            crc32((const uint8_t*)(uintptr_t)KBASE,n)==FALCON_KERNEL_CRC32);}
    }
    ((CLOSE_FILE)file->close)(file);
    ((CLOSE_FILE)root->close)(root);
    return ok;
}
static void init_paging(void){
    pgtable=pages(0,6*4096u,1);
    if(!pgtable)return;
    clear((void*)(uintptr_t)pgtable,6*4096u);
    uint64_t*pml=(uint64_t*)(uintptr_t)pgtable;
    uint64_t*pdpt=(uint64_t*)(uintptr_t)(pgtable+4096);
    pml[0]=(pgtable+4096)|3u;
    for(uint32_t i=0;i<4;i++){
        pdpt[i]=(pgtable+8192u+(uint64_t)i*4096u)|3u;
        uint64_t*pd=(uint64_t*)(uintptr_t)(pgtable+8192u+(uint64_t)i*4096u);
        for(uint32_t j=0;j<512;j++)pd[j]=((uint64_t)(i*512+j)*0x200000u)|0x83u;
    }
}
static uint32_t memory_kind(uint32_t e){
    if(e==7||e==3||e==4)return 1;
    if(e==9)return 3;
    if(e==10)return 4;
    return 2;
}
static int prepare_info(uint8_t*mem,uint64_t size,uint64_t stride){
    if(stride<sizeof(MEMDESC)||size%stride||!size||size>MAPBUF_LEN)return 0;
    bootinfo=(uint8_t*)(uintptr_t)info_addr;clear(bootinfo,BOOTINFO_LEN);
    mbpos=8;
    uint8_t*fb=make_tag(FALCON_BOOT_TAG_FB,sizeof(struct falcon_boot_fb));
    if(!fb)return 0;
    w64(fb+8,framebuffer);w32(fb+16,pitch);w32(fb+20,width);w32(fb+24,height);
    fb[28]=32;fb[29]=1;
    fb[32]=16;fb[33]=8;fb[34]=8;fb[35]=8;fb[36]=0;fb[37]=8;
    uint32_t n=(uint32_t)(size/stride);
    if(n>(BOOTINFO_LEN-8-40-16-8-sizeof wifi_boot_record-16)/24)return 0;
    uint8_t*mm=make_tag(FALCON_BOOT_TAG_MEMORY,16+n*24u);
    if(!mm)return 0;
    w32(mm+8,24);w32(mm+12,0);
    uint32_t count=0;
    for(uint32_t i=0;i<n;i++){
        MEMDESC*e=(MEMDESC*)(mem+(uint64_t)i*stride);
        if(e->pages==0)continue;
        if(e->pages>UINT64_MAX/4096u||e->physical>UINT64_MAX-e->pages*4096u)return 0;
        uint8_t*d=mm+16+count*24u;
        w64(d,e->physical);w64(d+8,e->pages*4096u);
        w32(d+16,memory_kind(e->type));w32(d+20,0);count++;
    }
    w32(mm+4,16+count*24u);
    mbpos=pad8((uint32_t)(mm-bootinfo)+16+count*24u);
    falcon_uefi_wifi_direct(st,mem,size,stride,pgtable,&wifi_boot_record);
    uint8_t*wr=make_tag(FALCON_WIFI_BOOT_TAG,8+sizeof wifi_boot_record);
    if(!wr)return 0;
    cp(wr+8,&wifi_boot_record,sizeof wifi_boot_record);
    if(!make_tag(FALCON_BOOT_TAG_END,8))return 0;
    w32(bootinfo,mbpos);w32(bootinfo+4,FALCON_BOOT_ABI_VERSION);
    return falcon_boot_validate(bootinfo,BOOTINFO_LEN);
}
STATUS EfiMain(HANDLE image,ST*system){
    st=system;bs=system->boot;
    trace("FALCONBOOT/1 START\n");
    uint64_t cr4;__asm__ volatile("mov %%cr4,%0":"=r"(cr4));
    if(cr4&(1ull<<12)){trace("FALCONBOOT/1 FAIL LA57\n");return 1;}
    if(!select_video()){trace("FALCONBOOT/1 FAIL GOP\n");return 1;}
    trace("FALCONBOOT/1 GOP\n");
    paint_loader();
    if(!load_image(image)){trace("FALCONBOOT/1 FAIL KERNEL ADDRESS/READ\n");return fail_screen(4,"ERROR KERNEL LOAD");}
    trace("FALCONBOOT/1 KERNEL\n");
    trace("FALCONBOOT/1 KERNEL CRC32 OK\n");
    stage(5,"05 ALLOCATE TABLES",0);
    info_addr=pages(0,BOOTINFO_LEN,1);
    map_addr=pages(0,MAPBUF_LEN,1);
    stack=pages(0,65536u,1);
    init_paging();
    if(!info_addr||!map_addr||!stack||!pgtable){
        trace("FALCONBOOT/1 FAIL ALLOC\n");return fail_screen(5,"ERROR PAGE ALLOCATION");
    }
    if(wifi_opt_in()){
        stage(6,"06 WIFI FIRMWARE PROBE",0);
        falcon_uefi_wifi_probe(bs,&wifi_boot_record);
        trace("FALCONBOOT/1 WIFI PROBE DONE\n");
    }else{
        wifi_boot_record.version=FALCON_WIFI_BOOT_VERSION;
        wifi_boot_record.flags=0;
        trace("FALCONBOOT/1 WIFI PROBE SKIPPED\n");
    }
    trace("FALCONBOOT/1 MENU DRAWN\n");
    stage(7,"07 MEMORY MAP",0);
    GET_MEMORY_MAP get=EFI_FN(bs,4,GET_MEMORY_MAP);
    EXIT_BOOT_SERVICES exit_boot=EFI_FN(bs,26,EXIT_BOOT_SERVICES);
    for(uint32_t try=0;try<5;try++){
        uint64_t n=MAPBUF_LEN,key=0,stride=0;uint32_t version=0;
        if(get(&n,(MEMDESC*)(uintptr_t)map_addr,&key,&stride,&version) ||
           !stride||n>MAPBUF_LEN){trace("FALCONBOOT/1 FAIL MEMMAP\n");stage(7,"ERROR MEMORY MAP",1);return 4;}
        if(!prepare_info((uint8_t*)(uintptr_t)map_addr,n,stride)){
            trace("FALCONBOOT/1 FAIL PRIVATE ABI\n");stage(7,"ERROR BOOT ABI",1);return 4;
        }
        stage(8,"08 EXIT UEFI",0);
        if(exit_boot(image,key)==0){
            stage(9,"09 KERNEL HANDOFF",0);
            trace("FALCONBOOT/1 HANDOFF\n");
            falcon_jump_to_kernel((uint64_t)FALCON_KERNEL_ENTRY,
                                  info_addr,pgtable,stack+65536u);
            for(;;)__asm__ volatile("hlt");
        }
    }
    trace("FALCONBOOT/1 FAIL EXITBS\n");return 5;
}
