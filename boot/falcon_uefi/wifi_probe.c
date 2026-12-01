/* UEFI 2.10 PCI I/O, section 14.4. Read-only device register probe.
 * No PCI command writes, RF writes or device DMA transfers.
 * A common-buffer mapping is measured, then released before handoff. */
#include "wifi_probe.h"
typedef struct {void *f[18];} PCI_IO;
typedef STATUS (*LOCATE_HANDLES)(uint32_t,const GUID*,void*,uint64_t*,HANDLE**);
typedef STATUS (*HANDLE_PROTOCOL)(HANDLE,const GUID*,void**);
typedef STATUS (*FREE_POOL)(void*);
typedef STATUS (*CFG_READ)(PCI_IO*,uint32_t,uint32_t,uint64_t,void*);
typedef STATUS (*MEM_READ)(PCI_IO*,uint32_t,uint8_t,uint64_t,uint64_t,void*);
typedef STATUS (*GET_LOCATION)(PCI_IO*,uint64_t*,uint64_t*,uint64_t*,uint64_t*);
typedef STATUS (*GET_BAR)(PCI_IO*,uint8_t,uint64_t*,void**);
typedef STATUS (*ALLOC_DMA)(PCI_IO*,uint32_t,uint32_t,uint64_t,void**,uint64_t);
typedef STATUS (*FREE_DMA)(PCI_IO*,uint64_t,void*);
typedef STATUS (*MAP_DMA)(PCI_IO*,uint32_t,void*,uint64_t*,uint64_t*,void**);
typedef STATUS (*UNMAP_DMA)(PCI_IO*,void*);
static const GUID pci_id=GUID_VAL(0x4cf5b200,0x68b8,0x4ca5,0x9e,0xec,0xb2,0x3e,0x3f,0x50,0x02,0x9a);
static void clear(void*p,uint64_t n){uint8_t*b=p;while(n--)*b++=0;}
static uint64_t get64(const uint8_t*p){uint64_t n=0;for(unsigned k=0;k<8;k++)n|=(uint64_t)p[k]<<(8*k);return n;}
static int config32(PCI_IO*p,unsigned a,uint32_t*v){return !((CFG_READ)p->f[6])(p,2,a,1,v);}
static int config8(PCI_IO*p,unsigned a,uint8_t*v){return !((CFG_READ)p->f[6])(p,0,a,1,v);}
static unsigned pm_state(PCI_IO*p){
 uint32_t c;if(!config32(p,4,&c)||!(c&0x00100000u))return 255;
 uint8_t off;if(!config8(p,0x34,&off))return 255;
 uint64_t seen=0;
 for(unsigned k=0;k<48&&off;k++){
  if(off<0x40||off>0xfc||(off&3u)||(seen&(1ULL<<(off/4))))return 255;
  seen|=1ULL<<(off/4);uint8_t cap,next,csr;
  if(!config8(p,off,&cap)||!config8(p,off+1,&next))return 255;
  if(cap==1&&off<=0xf8&&config8(p,off+4,&csr))return csr&3u;
  off=next;
 }
 return 255;
}
static void resources(BS*bs,PCI_IO*p,struct falcon_wifi_boot_record*r){
 uint32_t bar;
 if(!config32(p,0x18,&bar)||!bar||bar==0xffffffffu||(bar&1u))return;
 void *list=0;uint64_t supports=0;
 if(((GET_BAR)p->f[16])(p,2,&supports,&list)||!list)return;
 const uint8_t*q=list;
 /* ACPI QWord Address Space resource: length 43, memory type 0.
  * Record fields without assuming translation sign or host equivalence. */
 if(q[0]==0x8a&&q[1]==0x2b&&q[2]==0&&q[3]==0){
  uint64_t min=get64(q+14),len=get64(q+38),translation=get64(q+30);
  if(len>=0x4000&&len<=0x1000000&&min<=UINT64_MAX-len){
   r->resource_min=min;r->resource_len=len;r->translation=translation;r->bar_index=2;r->flags|=FWIFI_BAR;
  }
 }
 ((FREE_POOL)bs->f[6])(list);
}
static void observe_regs(PCI_IO*p,struct falcon_wifi_boot_record*r){
 if(!(r->flags&FWIFI_BAR)||!(r->command&2)||r->pm_state!=0)return;
 uint32_t sys,fw;
 if(((MEM_READ)p->f[2])(p,2,2,0xf0,1,&sys)||sys==0xffffffffu||
    ((MEM_READ)p->f[2])(p,2,2,0x80,1,&fw)||fw==0xffffffffu)return;
 r->sys_cfg=sys;r->firmware_status=fw;r->flags|=FWIFI_MMIO_READ;
 uint8_t mac[6];clear(mac,6);if(((MEM_READ)p->f[2])(p,0,2,0x610,6,mac))return;
 unsigned any=0,all=255;for(unsigned j=0;j<6;j++){any|=mac[j];all&=mac[j];}
 r->mac_valid=any&&all!=255&&!(mac[0]&1);
}
static void dma_probe(PCI_IO*p,struct falcon_wifi_boot_record*r){
 if((r->command&4)||r->pm_state!=0)return;
 void *cpu=0,*mapping=0;
 if(((ALLOC_DMA)p->f[11])(p,0,4,1,&cpu,0)||!cpu)return;
 uint64_t n=4096,device=0;clear(cpu,n);
 if(!((MAP_DMA)p->f[9])(p,2,cpu,&n,&device,&mapping)){
  r->dma_cpu=(uint64_t)(uintptr_t)cpu;r->dma_device=device;r->dma_len=n;
  r->flags|=FWIFI_DMA_MAP;
  if(n==4096&&device<0x100000000ULL&&n<=0x100000000ULL-device)r->flags|=FWIFI_DMA32;
  if(((UNMAP_DMA)p->f[10])(p,mapping))return; /* never free a still mapped allocation */
  r->flags|=FWIFI_DMA_UNMAPPED;
 }
 if(!((FREE_DMA)p->f[12])(p,1,cpu))r->flags|=FWIFI_DMA_FREED;
}
void falcon_uefi_wifi_probe(BS*bs,struct falcon_wifi_boot_record*r){
 clear(r,sizeof *r);r->version=FALCON_WIFI_BOOT_VERSION;r->pm_state=255;r->bar_index=255;
 if(!bs)return;
 uint64_t n=0;HANDLE*handles=0;
 if(((LOCATE_HANDLES)bs->f[36])(2,&pci_id,0,&n,&handles)||!handles)return;
 PCI_IO*selected=0;
 for(uint64_t k=0;k<n&&k<4096;k++){
  PCI_IO*p=0;uint32_t id,cs,cls,sub;
  if(((HANDLE_PROTOCOL)bs->f[16])(handles[k],&pci_id,(void**)&p)||!p||
     !config32(p,0,&id)||id!=0xb72310ecu||
     !config32(p,8,&cls)||(cls>>16)!=0x0280u||
     !config32(p,4,&cs)||!config32(p,0x2c,&sub))continue;
  uint64_t seg,bus,dev,fn;
  if(((GET_LOCATION)p->f[14])(p,&seg,&bus,&dev,&fn)||seg||bus>255||dev>31||fn>7)continue;
  if(selected){r->flags|=FWIFI_MULTIPLE;break;}
  selected=p;r->flags|=FWIFI_FOUND;r->bdf=(uint32_t)((bus<<16)|(dev<<8)|fn);
  r->command=cs&65535u;r->revision=cls&255u;r->subsystem=sub;r->pm_state=pm_state(p);
  if(r->pm_state==0)r->flags|=FWIFI_PM_D0;
 }
 if(selected&&!(r->flags&FWIFI_MULTIPLE)){resources(bs,selected,r);observe_regs(selected,r);dma_probe(selected,r);}
 ((FREE_POOL)bs->f[6])(handles);
}
