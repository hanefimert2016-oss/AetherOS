#ifndef FALCON_DMAR_H
#define FALCON_DMAR_H
/* Original, bounded parser of ACPI DMAR structures and read-only Intel
 * VT-d status. Intel VT-d rev 4.1: DRHD (type 0), GSTS+0x1c TES bit 31.
 * No firmware context table reuse or writes to IOMMU registers. */
typedef __UINT8_TYPE__ fd_u8;
typedef __UINT32_TYPE__ fd_u32;
typedef __UINT64_TYPE__ fd_u64;
#define FALCON_DMAR_MAX 8u
static inline fd_u32 fd16(const fd_u8*p){return (fd_u32)p[0]|((fd_u32)p[1]<<8);}
static inline fd_u32 fd32(const fd_u8*p){return fd16(p)|(fd16(p+2)<<16);}
static inline fd_u64 fd64(const fd_u8*p){return fd32(p)|((fd_u64)fd32(p+4)<<32);}
static inline int falcon_dmar_parse(const fd_u8*t,fd_u32 n,fd_u64*units,fd_u32*count){
 if(!t||!units||!count||n<48||n>65536||fd32(t)!=0x52414d44u||fd32(t+4)!=n||t[36]<31||t[36]>63)return 0;
 unsigned sum=0;for(fd_u32 j=0;j<n;j++)sum+=t[j];
 if(sum&255u)return 0;
 fd_u32 k=0;
 for(fd_u32 off=48;off<n;){
  if(n-off<4)return 0;
  fd_u32 type=fd16(t+off),len=fd16(t+off+2);
  if(len<4||len>n-off||type>6)return 0;
  if(type==0){
   if(len<16||k>=FALCON_DMAR_MAX)return 0;
   fd_u64 base=fd64(t+off+8);
   /* Current boot maps low physical MMIO only. Unsupported high units
    * remain blocked, not silently skipped. Check every segment/unit. */
   if(!base||(base&4095u)||base>0xfffff000ULL)return 0;
   for(fd_u32 j=0;j<k;j++)if(units[j]==base)return 0;
   units[k++]=base;
   /* Validate all device scopes, including bridge path pairs. */
   for(fd_u32 p=off+16;p<off+len;){
    if(off+len-p<6)return 0;
    fd_u32 sl=t[p+1];if(sl<8||(sl&1)||sl>off+len-p)return 0;
    for(fd_u32 j=p+6;j<p+sl;j+=2)if(t[j]>31||t[j+1]>7)return 0;
    p+=sl;
   }
  }
  off+=len;
 }
 if(!k)return 0;
 *count=k;return 1;
}
typedef int (*falcon_dmar_read_fn)(void*,fd_u64,fd_u32*);
enum { FDM_UNKNOWN=0,FDM_INACTIVE=1,FDM_ACTIVE=2 };
static inline int falcon_dmar_status(const fd_u64*units,fd_u32 count,falcon_dmar_read_fn read,void*ctx){
 if(!units||!read||!count||count>FALCON_DMAR_MAX)return FDM_UNKNOWN;
 int active=0;
 for(fd_u32 i=0;i<count;i++){
  fd_u64 b=units[i];fd_u32 version,gsts,again;
  if(!b||(b&4095u)||b>0xfffff000ULL||
     !read(ctx,b,&version)||version==0xffffffffu||!(version&0xf0u)||
     !read(ctx,b+0x1c,&gsts)||!read(ctx,b+0x1c,&again)||
     gsts==0xffffffffu||again==0xffffffffu)return FDM_UNKNOWN;
  if((gsts|again)&0x80000000u)active=1;
 }
 return active?FDM_ACTIVE:FDM_INACTIVE;
}
#endif
