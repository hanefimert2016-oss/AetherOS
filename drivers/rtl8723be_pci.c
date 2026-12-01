/* Standard PCI Local Bus configuration space, no vendor writes. */
#include "rtl8723be_pci.h"
typedef falcon_u32 u32;typedef falcon_u64 u64;
int falcon_rtl8723be_probe(falcon_pci_read32 read,u32 bus,u32 dev,u32 fn,struct falcon_rtl8723be_pci*out){
 if(!read||!out||bus>255||dev>31||fn>7)return 0;
 if(read(bus,dev,fn,0)!=0xb72310ecu)return 0;
 u32 cls=read(bus,dev,fn,8),head=read(bus,dev,fn,12);
 if((cls>>16)!=0x0280u||((head>>16)&127u)!=0)return 0;
 struct falcon_rtl8723be_pci r={0};r.bdf=(bus<<16)|(dev<<8)|fn;r.revision=cls&255u;r.subsystem=read(bus,dev,fn,0x2c);u32 cs=read(bus,dev,fn,4);r.command=cs&65535u;r.power_state=255;r.bar_index=255;
 for(unsigned i=0;i<6;i++){
  u32 v=read(bus,dev,fn,0x10+4*i);if(!v||v==0xffffffffu)continue;
  if(v&1){if(!r.io_bar)r.io_bar=v&~3u;continue;}
  unsigned type=(v>>1)&3u;u64 base=(u64)(v&~15u);unsigned index=i;
  if(type==2){if(i==5){r.malformed_caps=1;break;}base|=(u64)read(bus,dev,fn,0x10+4*(++i))<<32;}
  else if(type!=0)continue;
  if(base&&!r.memory_bar){r.memory_bar=base;r.bar_index=(falcon_u8)index;}
 }
 if(cs&0x00100000u){
  u32 p=read(bus,dev,fn,0x34)&255u,seen[8]={0};unsigned loops=0;
  while(p){if(++loops>48||p<0x40||p>0xfc||(p&3u)){r.malformed_caps=1;break;}
   unsigned slot=p/4;if(seen[slot/32]&(1u<<(slot%32))){r.malformed_caps=1;break;}seen[slot/32]|=1u<<(slot%32);
   u32 val=read(bus,dev,fn,p);if(val==0xffffffffu){r.malformed_caps=1;break;}
   switch(val&255u){case 1:if(p<=0xf8){r.pm_cap=(falcon_u8)p;r.power_state=(falcon_u8)(read(bus,dev,fn,p+4)&3u);}else r.malformed_caps=1;break;case 0x10:r.pcie_cap=(falcon_u8)p;break;case 5:r.msi_cap=(falcon_u8)p;break;case 0x11:r.msix_cap=(falcon_u8)p;break;default:break;}
   p=(val>>8)&255u;
  }
 }
 *out=r;return 1;
}
