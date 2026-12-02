#ifndef FALCON_QEMU_PCI_IO_H
#define FALCON_QEMU_PCI_IO_H
#include "falcon.h"
/* Only QEMU TCG emulated devices. Physical and passthrough DMA is not admitted. */
static inline bool qp_tcg(void){
 u32 a,b,c,d;
 __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(1u),"c"(0u));
 if(!(c&(1u<<31)))return false;
 __asm__ volatile("cpuid":"=a"(a),"=b"(b),"=c"(c),"=d"(d):"a"(0x40000000u),"c"(0u));
 return b==0x54474354u&&c==0x43544743u&&d==0x47435447u;
}
static inline u32 qp_in(u16 p){u32 v;__asm__ volatile("inl %1,%0":"=a"(v):"Nd"(p):"memory");return v;}
static inline void qp_out(u16 p,u32 v){__asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p):"memory");}
static inline u32 qp_cfg(u32 a,u32 o){qp_out(0xcf8,0x80000000u|a|(o&0xfcu));return qp_in(0xcfc);}
static inline void qp_cmd(u32 a,u16 cmd){qp_out(0xcf8,0x80000000u|a|4u);outw(0xcfc,cmd);}
static inline void qp_log(const char*s){for(;*s;s++)outb(0xe9,(u8)*s);}
static inline void qp_hex(u32 v){for(i32 i=28;i>=0;i-=4)outb(0xe9,(u8)"0123456789ABCDEF"[(v>>i)&15u]);}
static inline bool qp_find(u32 id,u32 cls,u32 *addr){
 if(!qp_tcg()){qp_log("\nPCI:TCG gate refused\n");return false;}
 for(u32 i=0;i<pci_inventory_count();i++)if(pci_inventory_field(i,0)==id&&pci_inventory_field(i,1)==cls){
  u32 bdf=pci_inventory_field(i,2);*addr=((bdf>>16)<<16)|(((bdf>>8)&31u)<<11)|((bdf&7u)<<8);
  return qp_cfg(*addr,0)==id;
 }return false;
}
static inline bool qp_iobar(u32 a,u32 o,u32 span,u16*out){
 u32 bar=qp_cfg(a,o),base=bar&~3u;
 if(!(bar&1u)||bar==0xffffffffu||base<0x1000u||base>0xffffu||span>0x10000u-base)return false;
 *out=(u16)base;return true;
}
static inline bool qp_dma32(const void*p,u32 n,u32 align){
 u64 a=(u64)(uintptr_t)p;return a>=0x100000u&&a<=0xffffffffu&&n&&!(a&(align-1u))&&n-1u<=0xffffffffu-a;
}
static inline void qp_barrier(void){__asm__ volatile("mfence":::"memory");}
#endif
