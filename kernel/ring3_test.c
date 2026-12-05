/* Real hardware privilege transition proof, QEMU-only opt-in build.
 *
 * Implements GDT user segments, a TSS/RSP0 kernel stack, a guarded physical
 * user page, U/S page table flags and an actual INT 0x80 syscall from CPL3.
 *
 * NOT a general process scheduler or ELF executor; this test only launches
 * pre-reviewed probe machine code, and restores the original kernel stack.
 */
#include "falcon.h"
#ifdef FALCON_RING3_TEST
#define USER_PAGE 0x20000000ull
#define USER_STACK (USER_PAGE+0x2000ull)
typedef struct __attribute__((packed)) {
    u32 reserved0;
    u64 rsp0,rsp1,rsp2;
    u64 reserved1;
    u64 ist[7];
    u64 reserved2;
    u16 reserved3,io_map;
} x64_tss;
typedef struct __attribute__((packed)) {u16 limit;u64 base;} gdt_pointer;
static u64 ring3_gdt[7] __attribute__((aligned(16)));
static x64_tss TSS;
static u8 trap_stack[32768] __attribute__((aligned(16)));
static u64 user_page_table[512] __attribute__((aligned(4096)));
static bool user_nx;
static bool sandbox_enable_nx(void){
    u32 a=0x80000000u,b,c,d;__asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d));
    if(a<0x80000001u)return false;
    a=0x80000001u;__asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d));
    if(!(d&(1u<<20)))return false;
    u32 lo,hi;__asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(0xc0000080u));
    lo=(lo|(1u<<11))&~1u; /* NXE on, unsupported SYSCALL instruction off */__asm__ volatile("wrmsr"::"a"(lo),"d"(hi),"c"(0xc0000080u):"memory");return true;
}
extern void ring3_enter(u64 instruction_pointer,u64 stack_pointer);
void ring3_gdt_install(void){
    user_nx=sandbox_enable_nx();
    k_memset(ring3_gdt,0,sizeof ring3_gdt);
    k_memset(&TSS,0,sizeof TSS);
    ring3_gdt[1]=0x00209A0000000000ull; /* 0x08 kernel code */
    ring3_gdt[2]=0x0000920000000000ull; /* 0x10 kernel data */
    ring3_gdt[3]=0x0020FA0000000000ull; /* 0x18 user code (+RPL3) */
    ring3_gdt[4]=0x0000F20000000000ull; /* 0x20 user data (+RPL3) */
    TSS.rsp0=(u64)(uintptr_t)(trap_stack+sizeof trap_stack);
    TSS.io_map=(u16)sizeof TSS; /* no user-space I/O port access */
    u64 base=(u64)(uintptr_t)&TSS;
    u64 limit=sizeof(TSS)-1u;
    ring3_gdt[5]=(limit&0xFFFFu)|((base&0xFFFFFFu)<<16)|
        ((u64)0x89<<40)|(((limit>>16)&15u)<<48)|
        (((base>>24)&255u)<<56);
    ring3_gdt[6]=base>>32;
    gdt_pointer ptr={sizeof(ring3_gdt)-1u,(u64)(uintptr_t)ring3_gdt};
    __asm__ volatile(
        "lgdt %0\n\t"
        "pushq $0x08\n\t"
        "leaq 1f(%%rip),%%rax\n\t"
        "pushq %%rax\n\t"
        "lretq\n\t"
        "1:\n\t"
        "movw $0x10,%%ax\n\t"
        "movw %%ax,%%ds\n\t"
        "movw %%ax,%%es\n\t"
        "movw %%ax,%%fs\n\t"
        "movw %%ax,%%gs\n\t"
        "movw %%ax,%%ss\n\t"
        "movw $0x28,%%ax\n\t"
        "ltr %%ax\n\t"
        :: "m"(ptr) : "rax","memory");
}
static bool free_ram(u64 start,u64 bytes){
    for(i32 i=0;i<MMAP_N;i++){
        if(MMAP[i].type!=1)continue;
        u64 low=MMAP[i].base,length=MMAP[i].length;
        if(start>=low && length>=bytes && start-low<=length-bytes)return true;
    }
    return false;
}
static bool map_guarded_user(const u8 *code,u32 code_bytes){
    if(!user_nx||!code||!code_bytes||code_bytes>4096)return false;
    if(!free_ram(USER_PAGE,0x3000))return false;
    u64 cr3=0;
    __asm__ volatile("mov %%cr3,%0":"=r"(cr3));
    u64 *root=(u64 *)(uintptr_t)(cr3&~0xfffull);
    if(!(root[0]&1u))return false;
    u64 *pdpt=(u64 *)(uintptr_t)(root[0]&~0xfffull);
    if(!(pdpt[0]&1u))return false;
    u64 *pd=(u64 *)(uintptr_t)(pdpt[0]&~0xfffull);
    u32 index=(u32)(USER_PAGE>>21)&511u;
    /* Require the original identity-mapped supervisor 2MiB page. */
    bool old_huge=(pd[index]&0x83u)==0x83u &&
                   (pd[index]&~0x1FFFFFull)==USER_PAGE;
    bool already=(pd[index]&~0xfffull)==(u64)(uintptr_t)user_page_table &&
                 (pd[index]&7u)==7u;
    if(!old_huge&&!already)return false;
    if(already){
        /* Make user code page writable only while no CPL3 task is running. */
        user_page_table[0]=USER_PAGE|0x07ull;
        __asm__ volatile("invlpg (%0)"::"r"((void *)(uintptr_t)USER_PAGE):"memory");
    }
    k_memset((void *)(uintptr_t)USER_PAGE,0,4096);
    k_memcpy((void *)(uintptr_t)USER_PAGE,code,code_bytes);
    k_memset((void *)(uintptr_t)USER_STACK,0,4096);
    k_memset(user_page_table,0,sizeof user_page_table);
    /* User executable page: present + user, not writable. */
    user_page_table[0]=USER_PAGE|0x05ull;
    /* Page 1 unmapped guard, page 2 writable user stack. */
    user_page_table[2]=USER_STACK|0x07ull|(1ull<<63); /* NX data/stack */
    root[0]|=4u;pdpt[0]|=4u;
    pd[index]=(u64)(uintptr_t)user_page_table|0x07ull;
    __asm__ volatile("mov %0,%%cr3"::"r"(cr3):"memory");
    return true;
}
/* A tiny reviewed regression binary, never exposed as general capability. */
static const u8 kernel_probe[]={
      0xB8,0x01,0x00,0x00,0x00, /* mov eax, 1 - write diagnostic */
      0xCD,0x80,               /* int 0x80 */
      0xB8,0x02,0x00,0x00,0x00, /* mov eax, 2 - exit */
      0xCD,0x80,               /* int 0x80 */
      0x0F,0x0B                /* ud2: impossible to return into user code */
    };
static bool ring3_exited,ring3_yielded;
static volatile bool sandbox_active;
static volatile u32 sandbox_start,sandbox_budget,sandbox_result;
static volatile bool sandbox_escape_cancel;
void ring3_set_escape_cancel(bool enabled){sandbox_escape_cancel=enabled;}
u32 ring3_syscall_action;
u64 ring3_user_fs_base;
static void sandbox_begin(u32 ticks){sandbox_result=0;sandbox_start=g_ticks;sandbox_budget=ticks;sandbox_active=true;}
static void sandbox_end(void){sandbox_active=false;}
/* Return to the saved kernel stack only for faults in an active user task.
 * Kernel faults, machine checks, NMI and double faults remain fatal. */
bool ring3_user_fault(u64 cs,u64 vector){
    if(!sandbox_active||(cs&3u)!=3u)return false;
    switch(vector){case 0:case 1:case 3:case 4:case 5:case 6:case 7:case 10:case 11:case 12:case 13:case 14:case 16:case 17:case 19:case 21:break;default:return false;}
    sandbox_result=(u32)vector+1u;sandbox_active=false;return true;
}
bool ring3_user_tick(u64 cs){
    if(!sandbox_active||(cs&3u)!=3u)return false;
    if(sandbox_escape_cancel&&kbd_escape_pending()){sandbox_result=0x101u;sandbox_active=false;return true;}
    if((u32)(g_ticks-sandbox_start)<sandbox_budget)return false;
    sandbox_result=0x100u;sandbox_active=false;return true;
}
static i32 current_native_pid=-1;
static bool image_job;
extern u64 ring3_saved_user_frame[20];
extern void ring3_resume(void);
u64 ring3_syscall_dispatch(u64 number){
    u16 cs;
    __asm__ volatile("mov %%cs,%0":"=r"(cs));
    ring3_syscall_action=0;
    if((cs&3u)!=0||!sandbox_active)return (u64)-1;
    if(image_job&&number!=2&&!(ring3_user_fs_base&&number==4))return (u64)-38;
    if(number==1){outb(0xE9,'U');return 0;}
    if(number==2){ring3_exited=true;ring3_syscall_action=1;return 0;} /* exit -> saved Ring0 stack */
    if(number==3)return current_native_pid<0?42u:(u64)(current_native_pid+1);
    if(number==4)return g_ticks; /* time ticks, no user pointer */
    if(number==5){ring3_yielded=true;ring3_syscall_action=2;return 0;} /* voluntary yield */
    return (u64)-38; /* ENOSYS */
}
bool ring3_probe(void){
    if(!map_guarded_user(kernel_probe,sizeof kernel_probe))return false;
    ring3_exited=false;
    sandbox_begin(100);
    ring3_enter(USER_PAGE,USER_STACK+4096-16);
    sandbox_end();return ring3_exited&&!sandbox_result;
}

/* Reviewed regression probes: exception, supervisor-page access, stack NX,
 * privileged I/O and timer-enforced termination. The production browser
 * is NOT authorized to launch untrusted scripts through this test API. */
static bool sandbox_case(const u8*code,u32 n,u32 result){
    if(!map_guarded_user(code,n))return false;
    ring3_exited=ring3_yielded=false;sandbox_begin(30);
    ring3_enter(USER_PAGE,USER_STACK+4096-16);sandbox_end();
    return sandbox_result==result&&!ring3_exited&&!ring3_yielded;
}
bool ring3_sandbox_demo(void){
    const u8 ud[]={0x0f,0x0b};
    const u8 io[]={0xe6,0xe9,0x0f,0x0b};
    const u8 guard[]={0x48,0xa1,0x00,0x10,0x00,0x20,0,0,0,0,0x0f,0x0b};
    const u8 kernelread[]={0x48,0xa1,0x00,0x10,0x00,0x00,0,0,0,0,0x0f,0x0b};
    const u8 stackexec[]={0x48,0xb8,0x00,0x20,0x00,0x20,0,0,0,0,0xff,0xe0};
    const u8 codewrite[]={0xc6,0x04,0x25,0x00,0x00,0x00,0x20,0x90,0x0f,0x0b};
    const u8 loop[]={0xeb,0xfe};
    return sandbox_case(ud,sizeof ud,7)&&sandbox_case(io,sizeof io,14)&&
        sandbox_case(guard,sizeof guard,15)&&sandbox_case(kernelread,sizeof kernelread,15)&&
        sandbox_case(stackexec,sizeof stackexec,15)&&sandbox_case(codewrite,sizeof codewrite,15)&&
        sandbox_case(loop,sizeof loop,0x100)&&ring3_probe();
}

#ifdef FALCON_IMAGE_WORKER
#include "../workers/falco_image_abi.h"
#include "../workers/falco_avc_aac_abi.h"
/* One synchronous worker, identity-mapped only while it is executing.
 * No user pointer syscall, no mapping of kernel or other physical RAM.
 * Restore the original supervisor PDEs and wipe the entire arena afterward.
 * No physical allocator exists yet: require the exact free firmware region. */
#ifdef FALCON_QUICKJS_WORKER
#include "../workers/falco_js_abi.h"
#define WORKER_MAX_REGIONS (FJ_MAX_ARENA/0x200000u)
#else
#define WORKER_MAX_REGIONS (FAVC_LARGE_ARENA/0x200000u)
#endif
static u64 image_pt[WORKER_MAX_REGIONS][512] __attribute__((aligned(4096)));
/* A synchronous private worker wipes every exposed byte before and after
 * execution. Use hardware string stores rather than a bytewise RAM loop. */
static void worker_clear(u32 bytes){
    void*dst=(void*)(uintptr_t)FI_BASE;u64 n=bytes/8u;
    __asm__ volatile("cld; rep stosq":"+D"(dst),"+c"(n):"a"(0ull):"memory");
}
static u8 image_fpu[512] __attribute__((aligned(16)));
static u8 worker_clean_fpu[512] __attribute__((aligned(16)));
extern const u8 _binary_falco_image_worker_bin_start[],_binary_falco_image_worker_bin_end[];
static bool fpu_begin(u64*oldcr0,u64*oldcr4){
    u32 a=1,b,c,d;__asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d));
    if((d&((1u<<24)|(1u<<25)|(1u<<26)))!=((1u<<24)|(1u<<25)|(1u<<26)))return false;
    __asm__ volatile("mov %%cr0,%0; mov %%cr4,%1":"=r"(*oldcr0),"=r"(*oldcr4));
    u64 cr0=(*oldcr0&~12ull)|2ull,cr4=*oldcr4|0x600ull;
    __asm__ volatile("mov %0,%%cr0; mov %1,%%cr4"::"r"(cr0),"r"(cr4):"memory");
    __asm__ volatile("fxsave64 (%0)"::"r"(image_fpu):"memory");
    k_memset(worker_clean_fpu,0,sizeof worker_clean_fpu);
    worker_clean_fpu[0]=0x7f;worker_clean_fpu[1]=0x03;worker_clean_fpu[24]=0x80;worker_clean_fpu[25]=0x1f;
    __asm__ volatile("fxrstor64 (%0)"::"r"(worker_clean_fpu):"memory");
    return true;
}
static void fpu_end(u64 cr0,u64 cr4){
    __asm__ volatile("fxrstor64 (%0); mov %1,%%cr4; mov %2,%%cr0"::"r"(image_fpu),"r"(cr4),"r"(cr0):"memory");
}
typedef bool (*worker_result_fn)(const void*,void*);
#ifdef FALCON_QUICKJS_WORKER
#include "../workers/falco_js_abi.h"
#endif
static bool worker_run(const u8*start,const u8*end,u32 text_bytes,const void*prefix,u32 prefix_size,const void*data,u32 bytes,u32 output_size,u64 fs_base,worker_result_fn read_result,void*ctx){
    u32 input_cap=sizeof(fi_input),output_offset=FI_OUTPUT,input_offset=FI_INPUT,stack_offset=FI_STACK,arena=FI_ARENA;
    bool large_avc=false;u32 job_ticks=300u;
    if(!fs_base&&text_bytes==FI_TEXT&&prefix&&prefix_size==sizeof(favc_request)){
        const favc_request*r=prefix;
        if(r->magic==FAVC_MAGIC&&favc_large_request(r)){
            large_avc=true;arena=FAVC_LARGE_ARENA;input_cap=FAVC_INPUT+sizeof *r;
            output_offset=FAVC_LARGE_OUTPUT;stack_offset=FAVC_LARGE_STACK;
            if(output_size>FAVC_LARGE_HEAP-FAVC_LARGE_OUTPUT-4096u)return false;
        }
    }
#ifdef FALCON_QUICKJS_WORKER
    u32 heap_bytes=0;
    if(fs_base==FI_BASE+FJ_TLS&&text_bytes==FJ_TEXT){
        if(!data||bytes<__builtin_offsetof(fj_input,pool))return false;
        const fj_input*request=data;
        u64 available=0;
        for(i32 j=0;j<MMAP_N;j++){
            if(MMAP[j].type!=1||MMAP[j].base>FI_BASE)continue;
            u64 delta=FI_BASE-MMAP[j].base;
            if(MMAP[j].length>delta&&MMAP[j].length-delta>available)available=MMAP[j].length-delta;
        }
        const u64 low_end=0x40000000ull-FI_BASE;
        if(available>low_end)available=low_end;
        heap_bytes=fj_select_heap(available,request->size+request->pool_used);
        if(!heap_bytes)return false;
        /* Heavy module graphs need time for actual compilation and initial jobs.
         * Retain a hard watchdog and the user's Escape cancellation. */
        job_ticks=request->pool_used>=FJ_MIB?4500u:1600u;
        arena=FJ_ARENA_FOR(heap_bytes);input_offset=FJ_INPUT;output_offset=FJ_OUTPUT;stack_offset=FJ_STACK_FOR(heap_bytes);input_cap=output_offset-input_offset-4096u;
        if(output_size>FJ_HEAP_BASE-FJ_OUTPUT-4096u)return false;
    }
#endif
    if(!data||!bytes||!read_result||prefix_size>input_cap||bytes>input_cap-prefix_size||!output_size||output_size>stack_offset-output_offset-4096u||text_bytes>FI_WORK||!user_nx||sandbox_active||!free_ram(FI_BASE,arena))return false;
    u64 code_bytes=(u64)(end-start);
    if(!code_bytes||code_bytes>FI_DATA_END)return false;
    u64 cr3;__asm__ volatile("mov %%cr3,%0":"=r"(cr3));
    u64*root=(u64*)(uintptr_t)(cr3&0x000ffffffffff000ull);
    if(!(root[0]&1u))return false;
    u64*pdpt=(u64*)(uintptr_t)(root[0]&0x000ffffffffff000ull);
    if(!(pdpt[0]&1u)||(pdpt[0]&0x80u))return false;
    u64*pd=(u64*)(uintptr_t)(pdpt[0]&0x000ffffffffff000ull);
    const u32 index=(u32)(FI_BASE>>21)&511u;
    const u32 regions=arena/0x200000u;
    if(!regions||regions>WORKER_MAX_REGIONS||index+regions>512u)return false;
    u64 original[WORKER_MAX_REGIONS],r0=root[0],p0=pdpt[0];
    for(u32 j=0;j<regions;j++){
        original[j]=pd[index+j];
        if((original[j]&0x87u)!=0x83u||(original[j]&0x000fffffffe00000ull)!=FI_BASE+(u64)j*0x200000ull)return false;
    }
    u64 old0,old4;if(!fpu_begin(&old0,&old4))return false;
    worker_clear(arena);
    k_memcpy((void*)(uintptr_t)FI_BASE,start,(u32)code_bytes);
    u8*in=(u8*)(uintptr_t)(FI_BASE+input_offset);void*out=(void*)(uintptr_t)(FI_BASE+output_offset);
    if(prefix_size)k_memcpy(in,prefix,prefix_size);k_memcpy(in+prefix_size,data,bytes);
    if(fs_base){u64*tls=(u64*)(uintptr_t)fs_base;tls[0]=fs_base;tls[5]=0x9d4b231a7180c500ull;}
#ifdef FALCON_QUICKJS_WORKER
    if(heap_bytes)*(u32*)(uintptr_t)(FI_BASE+FJ_HEAP_CONFIG)=heap_bytes;
#endif
    k_memset(image_pt,0,regions*4096u);
    const u32 input_end=input_offset+((prefix_size+bytes+4095u)&~4095u);
    const u32 output_end=output_offset+((output_size+4095u)&~4095u);
    for(u32 j=0;j<arena/4096u;j++){
        u32 offset=j*4096u;u64 flags=0;
        if(offset<text_bytes)flags=5u; /* RX */
        else if(offset<input_offset)flags=7u|(1ull<<63);
        else if(offset<input_end)flags=5u|(1ull<<63); /* input RO+NX */
#ifdef FALCON_QUICKJS_WORKER
        else if(heap_bytes&&offset>=FJ_HEAP_BASE&&offset<FJ_HEAP_BASE+heap_bytes)flags=7u|(1ull<<63);
#endif
        else if(large_avc&&offset>=FAVC_LARGE_HEAP&&offset<FAVC_LARGE_HEAP+FAVC_LARGE_HEAP_BYTES)flags=7u|(1ull<<63);
        else if((offset>=output_offset&&offset<output_end)||offset>=stack_offset)flags=7u|(1ull<<63);
        if(flags)image_pt[j/512u][j%512u]=(FI_BASE+offset)|flags;
    }
    root[0]|=4u;pdpt[0]|=4u;
    for(u32 j=0;j<regions;j++)pd[index+j]=(u64)(uintptr_t)image_pt[j]|7u;
    __asm__ volatile("mov %0,%%cr3"::"r"(cr3):"memory");
    image_job=true;ring3_exited=ring3_yielded=false;
    u32 fs_lo,fs_hi;__asm__ volatile("rdmsr":"=a"(fs_lo),"=d"(fs_hi):"c"(0xc0000100u));
#if defined(FALCON_QEMU_BROWSER_TEST) && defined(FALCON_QUICKJS_WORKER)
    if(heap_bytes){const char*tag="\nFALCO:HEAP js_mib=";while(*tag)outb(0xe9,(u8)*tag++);char num[16];k_itoa((i32)(FJ_MEMORY_LIMIT(heap_bytes)/FJ_MIB),num,10);for(u32 k=0;num[k];k++)outb(0xe9,(u8)num[k]);outb(0xe9,'\n');}
#endif
    ring3_user_fs_base=fs_base;sandbox_begin(large_avc?1200u:job_ticks);
    ring3_enter(FI_BASE,FI_BASE+arena-8u);
    sandbox_end();image_job=false;ring3_user_fs_base=0;
    __asm__ volatile("wrmsr"::"a"(fs_lo),"d"(fs_hi),"c"(0xc0000100u):"memory");
    for(u32 j=0;j<regions;j++)pd[index+j]=original[j];
    pdpt[0]=p0;root[0]=r0;
    __asm__ volatile("mov %0,%%cr3"::"r"(cr3):"memory");
    bool ok=ring3_exited&&!sandbox_result&&read_result(out,ctx);
#if defined(FALCON_QEMU_BROWSER_TEST) && defined(FALCON_QUICKJS_WORKER)
    if(fs_base==FI_BASE+FJ_TLS&&!ok){
        char n[16];const char*tag="\nFALCO:MODULE-DETAIL sandbox result=";while(*tag)outb(0xe9,(u8)*tag++);
        k_itoa((i32)sandbox_result,n,10);for(u32 i=0;n[i];i++)outb(0xe9,(u8)n[i]);
        tag=" stage=";while(*tag)outb(0xe9,(u8)*tag++);
        k_itoa((i32)((const fj_output*)out)->failure,n,10);for(u32 i=0;n[i];i++)outb(0xe9,(u8)n[i]);
        tag=" elapsed_ticks=";while(*tag)outb(0xe9,(u8)*tag++);
        k_itoa((i32)(g_ticks-sandbox_start),n,10);for(u32 i=0;n[i];i++)outb(0xe9,(u8)n[i]);outb(0xe9,'\n');
    }
#endif
    worker_clear(arena);
    fpu_end(old0,old4);return ok;
}
typedef struct {u32*pixels,*w,*h;} image_result;
static bool read_image(const void*data,void*ctx){
    const fi_output*out=data;image_result*r=ctx;
    if(out->status!=FI_OK||!out->width||!out->height||out->width>FI_DIM||out->height>FI_DIM)return false;
    *r->w=out->width;*r->h=out->height;k_memcpy(r->pixels,out->pixels,out->width*out->height*4u);return true;
}
bool falco_image_decode_isolated(const u8*data,u32 bytes,u32*pixels,u32*w,u32*h){
    if(!pixels||!w||!h)return false;
    image_result result={pixels,w,h};
    return worker_run(_binary_falco_image_worker_bin_start,_binary_falco_image_worker_bin_end,FI_TEXT,&bytes,sizeof bytes,data,bytes,sizeof(fi_output),0,read_image,&result);
}
typedef struct{u8*pixels;u32 w,h;} jpeg565_result;
static bool read_jpeg565(const void*data,void*ctx){
 const fi_output*out=data;jpeg565_result*r=ctx;
 if(out->status!=FI_OK||out->width!=r->w||out->height!=r->h||!r->w||r->w>320||!r->h||r->h>180)return false;
 for(u32 i=0;i<r->w*r->h;i++){u32 p=out->pixels[i],v=((p>>8)&0xf800u)|((p>>5)&0x07e0u)|((p>>3)&31u);r->pixels[2*i]=(u8)v;r->pixels[2*i+1]=(u8)(v>>8);}
 return true;
}
bool falco_jpeg565_isolated(const u8*data,u32 bytes,u8*pixels,u32 w,u32 h){
 if(!data||bytes<3||data[0]!=255||data[1]!=216||data[2]!=255||!pixels||!w||w>320||!h||h>180)return false;
 jpeg565_result r={pixels,w,h};
 return worker_run(_binary_falco_image_worker_bin_start,_binary_falco_image_worker_bin_end,FI_TEXT,&bytes,sizeof bytes,data,bytes,sizeof(fi_output),0,read_jpeg565,&r);
}
#include "../workers/falco_mp3_abi.h"
static bool read_mp3(const void*p,void*ctx){
 const fm3_result*r=p;fm3_result*out=ctx;
 if(r->status!=FM3_OK||!r->consumed||r->consumed>FM3_INPUT||r->frames>FM3_FRAMES||r->phase>=48000u||r->rate>48000u)return false;
 k_memcpy(out,r,sizeof *out);return true;
}
bool falco_mp3_isolated(const fm3_request*r,const u8*p,fm3_result*out){
 if(!r||!p||!out||r->magic!=FM3_MAGIC||!r->size||r->size>FM3_INPUT)return false;
 return worker_run(_binary_falco_image_worker_bin_start,_binary_falco_image_worker_bin_end,FI_TEXT,r,sizeof *r,p,r->size,sizeof *out,0,read_mp3,out)&&out->consumed<=r->size;
}
#include "../workers/falco_avc_aac_abi.h"
typedef struct{u8*rgb;u32 w,h,frames;} avc_copy;
static bool read_avc(const void*p,void*ctx){const favc_result*r=p;avc_copy*c=ctx;if(r->status!=FAVC_OK||r->width!=c->w||r->height!=c->h||r->frames!=c->frames)return false;k_memcpy(c->rgb,r->rgb565,c->w*c->h*2u*c->frames);return true;}
bool falco_avc_isolated(const favc_request*r,const u8*p,u8*out){
 if(!r||!p||!out||r->magic!=FAVC_MAGIC||!r->bytes||r->bytes>FAVC_INPUT||!r->w||r->w>FAVC_MAX_W||!r->h||r->h>FAVC_MAX_H||r->target>FAVC_MAX_GOP||favc_count(r)>favc_batch_limit(r->w,r->h)||favc_count(r)-1u>FAVC_MAX_GOP-r->target)return false;
 avc_copy c={out,r->w,r->h,favc_count(r)};return worker_run(_binary_falco_image_worker_bin_start,_binary_falco_image_worker_bin_end,FI_TEXT,r,sizeof *r,p,r->bytes,(u32)__builtin_offsetof(favc_result,rgb565)+r->w*r->h*2u*c.frames,0,read_avc,&c);
}
static bool read_aac(const void*p,void*ctx){const faac_result*r=p;if(r->status!=FAAC_OK||!r->consumed||r->consumed>FAAC_INPUT||r->last_offset>=r->consumed||!r->frames||r->frames>FAAC_MAX_FRAMES)return false;k_memcpy(ctx,r,sizeof *r);return true;}
bool falco_aac_isolated(const faac_request*r,const u8*p,faac_result*out){
 if(!r||!p||!out||r->magic!=FAAC_MAGIC||!r->bytes||r->bytes>FAAC_INPUT)return false;
 return worker_run(_binary_falco_image_worker_bin_start,_binary_falco_image_worker_bin_end,FI_TEXT,r,sizeof *r,p,r->bytes,sizeof *out,0,read_aac,out)&&out->consumed<=r->bytes;
}
#ifdef FALCON_QUICKJS_WORKER
extern const u8 _binary_falco_js_worker_bin_start[],_binary_falco_js_worker_bin_end[];
static bool read_js(const void*data,void*ctx){
    const fj_output*out=data;fj_output*result=ctx;
    if(out->status==FJ_FAILED&&out->failure>=1u&&out->failure<=7u){result->status=FJ_FAILED;result->failure=out->failure;for(u32 j=0;j+1u<sizeof result->detail;j++){u8 ch=(u8)out->detail[j];if(!ch)break;result->detail[j]=(ch>=32u&&ch<127u)?(char)ch:' ';}result->detail[sizeof result->detail-1u]=0;return true;}
    if(out->status==FJ_NEED_MODULE||out->status==FJ_NEED_FETCH){
        u32 n=0;while(n<sizeof out->missing&&out->missing[n])n++;
        if(!n||n>=sizeof out->missing)return false;
        result->status=out->status;k_memcpy(result->missing,out->missing,n+1u);return true;
    }
    if(out->status!=FJ_OK||out->page.count>FJ_NODES||out->style_used>FJ_STYLE_POOL||out->media_video_size>FJ_MEDIA_TRACK||out->media_audio_size>FJ_MEDIA_TRACK||(!out->media_video_size!=!out->media_audio_size))return false;
    bool cookie_end=false;for(u32 i=0;i<sizeof out->cookie;i++){u8 c=(u8)out->cookie[i];if(!c){cookie_end=true;break;}if(c<32u||c>=127u)return false;}if(!cookie_end)return false;
    for(u32 i=0;i<out->page.count;i++){
        u32 off=out->style_off[i];if(off){if(off>out->style_used)return false;bool end=false;for(u32 k=off-1;k<out->style_used&&k-(off-1)<FJ_INLINE_STYLE;k++){if(!out->style_pool[k]){end=true;break;}}if(!end)return false;}
        bool terminated=false;
        for(u32 j=0;j<sizeof out->page.nodes[i].text;j++)if(!out->page.nodes[i].text[j]){terminated=true;break;}
        const fj_node*n=&out->page.nodes[i];
        if(!terminated||n->hidden>1||n->removed>1||n->parent< -1||n->parent>=(i32)i)return false;
        const char*const strings[]={n->id,n->klass,n->tag};const u32 sizes[]={sizeof n->id,sizeof n->klass,sizeof n->tag};
        for(u32 k=0;k<3;k++){bool end=false;for(u32 j=0;j<sizes[k];j++)if(!strings[k][j]){end=true;break;}if(!end)return false;}
    }
    k_memcpy(result,out,sizeof *result);return true;
}
bool falco_quickjs_isolated(const fj_input*in,fj_output*out){
    if(!in||!out||in->module>1||in->size>FJ_SOURCE_MAX||in->page.count>FJ_NODES)return false;
    _Static_assert(sizeof(fj_input)<=FJ_OUTPUT-FJ_INPUT-4096u,"JS IPC input exceeds private arena");
    _Static_assert(sizeof(fj_output)<=FJ_HEAP_BASE-FJ_OUTPUT-4096u,"JS IPC output exceeds private arena");
    _Static_assert(FI_BASE+FJ_MAX_ARENA<=0x40000000ull,"JS arena crosses page directory");
    if(in->module_count>FJ_MODULES||in->pool_used>FJ_MODULE_POOL||in->external_root>1u||in->data_count>FJ_DATA_SCRIPTS||in->data_used>FJ_DATA_POOL||in->fetch_count>FJ_FETCH_MAX||in->fetch_used>FJ_FETCH_POOL)return false;
    return worker_run(_binary_falco_js_worker_bin_start,_binary_falco_js_worker_bin_end,FJ_TEXT,0,0,in,(u32)__builtin_offsetof(fj_input,pool)+in->pool_used,sizeof *out,FI_BASE+FJ_TLS,read_js,out);
}
#endif
#ifdef FALCON_QEMU_SANDBOX_SELFTEST
#include "falco-image-fixtures.inc"
bool falco_image_isolation_selftest(void){
    static u32 pixels[FI_PIXELS];u32 w,h;
    const u8*images[]={fixture_png,fixture_jpeg,fixture_webp,fixture_webp_lossy};
    u32 lengths[]={sizeof fixture_png,sizeof fixture_jpeg,sizeof fixture_webp,sizeof fixture_webp_lossy};
    for(u32 i=0;i<4;i++){
        w=h=0;
        if(!falco_image_decode_isolated(images[i],lengths[i],pixels,&w,&h)||w!=31||h!=19)return false;
        for(u32 j=0;j<w*h;j++){
            u32 p=pixels[j],r=(p>>16)&255,g=(p>>8)&255,b=p&255;
            if((p>>24)!=255||r<218||r>236||g<40||g>58||b<70||b>88)return false;
        }
    }
    const u8 malformed[]={137,'P','N','G',13,10,26,10,0,0,0,0};
    return !falco_image_decode_isolated(malformed,sizeof malformed,pixels,&w,&h);
}
#endif
#endif

/* Constrained ELF64 loader: at most one executable PT_LOAD segment of one
 * page. Fails closed; no dynamic linking, imports, relocation, writable code
 * or arbitrary kernel addresses. A future VM manager must own CR3/TSS.
 */
static bool stage_ring3_elf(const u8 *elf,u32 size,u8 text[4096],u64 *entry_out){
    static u8 arena[2u*1024u*1024u];
    u64 entry=0;
    u32 segments=0;
    if(!elf64_inspect(elf,size,&entry,&segments) || segments!=1 ||
       entry<0x400000ull || entry>=0x401000ull)return false;
    /* An ELF program may only contain one executable segment starting at
     * the base and fitting in a 4KiB user code page. */
    if(size<120u)return false;
    const u8 *p=elf+64;
    u32 phoff=(u32)elf[32]|((u32)elf[33]<<8)|
              ((u32)elf[34]<<16)|((u32)elf[35]<<24);
    if(phoff>size-56u)return false;
    p=elf+phoff;
    u32 typ=(u32)p[0]|((u32)p[1]<<8);
    u32 flags=(u32)p[4];
    u32 memsz=(u32)p[40]|((u32)p[41]<<8)|((u32)p[42]<<16)|((u32)p[43]<<24);
    u64 vaddr=(u64)p[16]|((u64)p[17]<<8)|((u64)p[18]<<16)|((u64)p[19]<<24);
    if(typ!=1||flags!=5||vaddr!=0x400000ull||memsz>4096u)return false;
    u64 staged_entry=0;
    if(!elf64_stage(elf,size,arena,sizeof arena,&staged_entry))return false;
    k_memcpy(text,arena,4096u);
    *entry_out=staged_entry;
    return true;
}
bool ring3_run_elf(const u8 *elf,u32 size){
    static u8 code[4096];
    u64 entry=0;
    if(!stage_ring3_elf(elf,size,code,&entry))return false;
    if(!map_guarded_user(code,4096u))return false;
    ring3_exited=false;ring3_yielded=false;
    current_native_pid=-1;
    sandbox_begin(100);
    ring3_enter(USER_PAGE+(entry-0x400000ull),USER_STACK+4096-16);
    sandbox_end();return ring3_exited&&!sandbox_result;
}
/* Two independently saved native ELF user tasks, switched only after
 * voluntary syscall(5). The kernel owns the frame and stack copies; user
 * memory stays limited to the mapped RX text and RW stack pages.
 * This is COOPERATIVE, not timer-preemptive or full per-process CR3.
 */
#define RING3_NATIVE_TASKS 2
typedef struct {
    bool runnable,started,finished;
    u8 text[4096],stack[4096];
    u64 frame[20],entry;
    u32 slices;
} native_task_t;
static native_task_t native_tasks[RING3_NATIVE_TASKS];
static u32 round_robin;
i32 ring3_spawn_elf(const u8 *elf,u32 len){
    for(i32 i=0;i<RING3_NATIVE_TASKS;i++){
        native_task_t *task=&native_tasks[i];
        if(task->runnable)continue;
        u64 entry=0;
        if(!stage_ring3_elf(elf,len,task->text,&entry))return -1;
        k_memset(task->stack,0,sizeof task->stack);
        task->entry=entry;task->slices=0;
        task->started=false;task->finished=false;task->runnable=true;
        return i;
    }
    return -1;
}
bool ring3_schedule_one(void){
    for(u32 search=0;search<RING3_NATIVE_TASKS;search++){
        u32 index=round_robin%RING3_NATIVE_TASKS;
        round_robin=(index+1)%RING3_NATIVE_TASKS;
        native_task_t *task=&native_tasks[index];
        if(!task->runnable)continue;
        if(task->slices>=32u){task->runnable=false;return false;}
        if(!map_guarded_user(task->text,4096u))return false;
        ring3_exited=false;ring3_yielded=false;current_native_pid=(i32)index;
        sandbox_begin(100);
        if(task->started){
            k_memcpy((void *)(uintptr_t)USER_STACK,task->stack,4096u);
            k_memcpy(ring3_saved_user_frame,task->frame,sizeof task->frame);
            ring3_resume();
        }else{
            task->started=true;
            ring3_enter(USER_PAGE+(task->entry-0x400000ull),USER_STACK+4096u-16u);
        }
        sandbox_end();task->slices++;
        current_native_pid=-1;
        if(sandbox_result){task->runnable=false;return false;}
        if(ring3_exited){
            task->runnable=false;task->finished=true;
        }else if(ring3_yielded){
            k_memcpy(task->stack,(const void *)(uintptr_t)USER_STACK,4096u);
            k_memcpy(task->frame,ring3_saved_user_frame,sizeof task->frame);
        }else {
            task->runnable=false;return false;
        }
        return true;
    }
    return false;
}
u32 ring3_native_running(void){
    u32 n=0;for(u32 i=0;i<RING3_NATIVE_TASKS;i++)
        if(native_tasks[i].runnable)n++;
    return n;
}
#ifdef FALCON_QEMU_ELF_TEST
static void set16(u8 *p,u16 n){p[0]=(u8)n;p[1]=(u8)(n>>8);}
static void set64(u8 *p,u64 n){
    for(u32 i=0;i<8;i++)p[i]=(u8)(n>>(i*8));
}
bool ring3_elf_demo(void){
    u8 image[192];k_memset(image,0,sizeof image);
    image[0]=0x7F;image[1]='E';image[2]='L';image[3]='F';
    image[4]=2;image[5]=1;image[6]=1;
    set16(image+16,2);set16(image+18,62);
    image[20]=1;set64(image+24,0x400000ull);
    set64(image+32,64);set16(image+52,64);
    set16(image+54,56);set16(image+56,1);
    image[64]=1;image[68]=5;set64(image+72,128);
    set64(image+80,0x400000ull);set64(image+96,30);
    set64(image+104,4096);set64(image+112,1);
    /* mov eax, SYS_getpid; int 0x80; cmp eax, 42; jne UD2;
     * mov eax, SYS_diag; int 0x80; mov eax, SYS_exit; int 0x80 */
    static const u8 program[]={
        0xB8,3,0,0,0,0xCD,0x80,
        0x3D,42,0,0,0,0x75,0x0E,
        0xB8,1,0,0,0,0xCD,0x80,
        0xB8,2,0,0,0,0xCD,0x80,0x0F,0x0B
    };
    k_memcpy(image+128,program,sizeof program);
    return ring3_run_elf(image,128u+sizeof program);
}
#endif


#ifdef FALCON_QEMU_SCHED_TEST
static void native16(u8 *p,u16 n){p[0]=(u8)n;p[1]=(u8)(n>>8);}
static void native64(u8 *p,u64 n){
    for(u32 j=0;j<8;j++)p[j]=(u8)(n>>(j*8));
}
bool ring3_sched_demo(void){
    static const u8 commands[]={
        0xB8,5,0,0,0,0xCD,0x80, /* syscall yield */
        0xB8,1,0,0,0,0xCD,0x80, /* syscall diagnostic */
        0xB8,2,0,0,0,0xCD,0x80, /* syscall exit */
        0x0F,0x0B
    };
    u8 image[192];k_memset(image,0,sizeof image);
    image[0]=0x7f;image[1]='E';image[2]='L';
    image[3]='F';image[4]=2;image[5]=1;image[6]=1;
    native16(image+16,2);native16(image+18,62);
    image[20]=1;native64(image+24,0x400000ull);
    native64(image+32,64u);
    native16(image+52,64);native16(image+54,56);native16(image+56,1);
    image[64]=1;image[68]=5;
    native64(image+72,128u);native64(image+80,0x400000ull);
    native64(image+96,sizeof commands);
    native64(image+104,4096u);native64(image+112,1u);
    k_memcpy(image+128,commands,sizeof commands);
    if(ring3_spawn_elf(image,128u+sizeof commands)!=0)return false;
    if(ring3_spawn_elf(image,128u+sizeof commands)!=1)return false;
    for(u32 step=0;step<4;step++){
        outb(0xE9,(step&1u)?'B':'A');
        if(!ring3_schedule_one())return false;
    }
    return !native_tasks[0].runnable && !native_tasks[1].runnable &&
        native_tasks[0].finished && native_tasks[1].finished &&
        native_tasks[0].slices==2 && native_tasks[1].slices==2;
}
#endif

#endif
