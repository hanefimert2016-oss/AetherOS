/* UEFI 2.10 PCI I/O, section 14.4. Read-only device register probe.
 * No PCI command writes, RF writes or device DMA transfers.
 * A common-buffer mapping is measured, then released before handoff. */
#include "wifi_probe.h"
#include "../falcon_boot_abi.h"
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
  uint64_t pci_bar=bar&~15u;
  uint32_t high=0;
  if((bar&6u)==4u){
   if(!config32(p,0x1c,&high)){((FREE_POOL)bs->f[6])(list);return;}
   pci_bar|=(uint64_t)high<<32;
  }
  if(len>=0x4000&&len<=0x1000000&&min<=UINT64_MAX-len&&(!translation?min==pci_bar:1)){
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
 clear(r,sizeof *r);r->version=FALCON_WIFI_BOOT_VERSION;r->flags=FWIFI_PROBED;r->pm_state=255;r->bar_index=255;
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

/* Firmware ACPI tables are inspected only while Boot Services exist and
 * only inside memory-map-backed ranges. Fail closed on missing/malformed
 * ACPI, a remapping unit, unsupported page attributes or RAM aliasing. */
struct config_entry { GUID guid; void *table; };
static const GUID acpi2=GUID_VAL(0x8868e871,0xe4f1,0x11d3,0xbc,0x22,0,0x80,0xc7,0x3c,0x88,0x81);
static int equal_bytes(const void*a,const void*b,unsigned n){const uint8_t*x=a,*y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
static uint32_t get32(const uint8_t*p){return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;}
static int sum_ok(const uint8_t*p,unsigned n){unsigned s=0;while(n--)s+=*p++;return !(s&255u);}
static int table_range(const uint8_t*map,uint64_t bytes,uint64_t stride,uint64_t address,uint64_t length){
 if(!address||!length||address>=0x100000000ULL||length>0x100000000ULL-address||stride<sizeof(MEMDESC)||bytes%stride)return 0;
 for(uint64_t pos=0;pos<bytes;pos+=stride){
  const MEMDESC*d=(const MEMDESC*)(map+pos);
  if(d->pages>UINT64_MAX/4096u)continue;
  uint64_t size=d->pages*4096u;
  if(d->physical>UINT64_MAX-size)continue;
  if((d->type==0||d->type==5||d->type==6||d->type==9||d->type==10)&&
     address>=d->physical&&address-d->physical<=size&&length<=size-(address-d->physical))return 1;
 }
 return 0;
}
static int dma_topology(ST*st,const uint8_t*map,uint64_t bytes,uint64_t stride,struct falcon_wifi_boot_record*r){
 r->dmar_count=0;r->flags&=~(FWIFI_DMAR_MAPPED|FWIFI_DMAR_INACTIVE);
 if(!st||!st->config||st->nconfig>1024)return 0;
 const struct config_entry*e=st->config;const uint8_t*rsdp=0;
 for(uint64_t i=0;i<st->nconfig;i++)if(equal_bytes(&e[i].guid,&acpi2,16))rsdp=e[i].table;
 if(!table_range(map,bytes,stride,(uint64_t)(uintptr_t)rsdp,36)||!equal_bytes(rsdp,"RSD PTR ",8)||rsdp[15]<2||!sum_ok(rsdp,20))return 0;
 unsigned rn=get32(rsdp+20);if(rn<36||rn>4096||!table_range(map,bytes,stride,(uint64_t)(uintptr_t)rsdp,rn)||!sum_ok(rsdp,rn))return 0;
 uint64_t root=get64(rsdp+24);if(!table_range(map,bytes,stride,root,36))return 0;
 const uint8_t*x=(const uint8_t*)(uintptr_t)root;
 unsigned n=get32(x+4);if(!equal_bytes(x,"XSDT",4)||n<36||n>65536||(n-36)%8||!table_range(map,bytes,stride,root,n)||!sum_ok(x,n))return 0;
 for(unsigned off=36;off<n;off+=8){
  uint64_t a=get64(x+off);if(!table_range(map,bytes,stride,a,36))return 0;
  const uint8_t*t=(const uint8_t*)(uintptr_t)a;unsigned len=get32(t+4);
  if(len<36||len>0x200000||!table_range(map,bytes,stride,a,len)||!sum_ok(t,len))return 0;
  if(equal_bytes(t,"IVRS",4)||equal_bytes(t,"IORT",4))return -1;
  if(equal_bytes(t,"DMAR",4)){
   if(r->dmar_count||!falcon_dmar_parse(t,len,r->dmar_units,&r->dmar_count))return -1;
  }
 }
 return 1;
}
void falcon_uefi_wifi_direct(ST*st,const uint8_t*map,uint64_t bytes,uint64_t stride,uint64_t tables,struct falcon_wifi_boot_record*r){
 r->flags&=~FWIFI_DIRECT;
 #define FAIL_GATE(n) do{r->reserved=(n);return;}while(0)
 if(!(r->flags&FWIFI_PROBED))FAIL_GATE(FWG_SKIPPED);
 if(!(r->flags&FWIFI_FOUND))FAIL_GATE(FWG_NO_CARD);
 if(r->flags&FWIFI_MULTIPLE)FAIL_GATE(FWG_MULTIPLE);
 if(r->command&4)FAIL_GATE(FWG_OWNER);
 if(!(r->flags&FWIFI_PM_D0))FAIL_GATE(FWG_POWER);
 if(!(r->flags&FWIFI_BAR)||r->translation||!r->resource_len||
    r->resource_min<0x10000000ULL||r->resource_min>=0x100000000ULL||
    r->resource_len>0x100000000ULL-r->resource_min)FAIL_GATE(FWG_BAR);
 if(!(r->flags&FWIFI_DMA_MAP))FAIL_GATE(FWG_DMA_MAP);
 if((r->flags&(FWIFI_DMA_UNMAPPED|FWIFI_DMA_FREED))!=(FWIFI_DMA_UNMAPPED|FWIFI_DMA_FREED))FAIL_GATE(FWG_DMA_RELEASE);
 if(!(r->flags&FWIFI_DMA32)||r->dma_cpu!=r->dma_device||!r->dma_cpu||r->dma_len!=4096)FAIL_GATE(FWG_DMA_ADDRESS);
 if(!tables||tables>=0x100000000ULL-24576||stride<sizeof(MEMDESC)||bytes%stride)FAIL_GATE(FWG_TABLES);
 uint64_t start=r->resource_min&~0x1fffffULL,end=start+0x200000ULL;
 if(r->resource_min+r->resource_len>end)FAIL_GATE(FWG_BAR);
 int remap=dma_topology(st,map,bytes,stride,r);
 if(remap<0)FAIL_GATE(FWG_REMAPPER);
 if(!remap)FAIL_GATE(FWG_ACPI);
 /* No RAM, ACPI or runtime data may share the 2 MiB MMIO mapping. */
 for(uint64_t pos=0;pos<bytes;pos+=stride){
  const MEMDESC*d=(const MEMDESC*)(map+pos);
  if(d->pages>UINT64_MAX/4096u||d->physical>UINT64_MAX-d->pages*4096u)FAIL_GATE(FWG_TABLES);
  if(d->physical<end&&start<d->physical+d->pages*4096u&&d->type!=0&&d->type!=11)FAIL_GATE(FWG_MMIO_ALIAS);
 }
 uint32_t eax=1,ebx,ecx,edx;
 __asm__ volatile("cpuid":"+a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx));
 if(!(edx&(1u<<16)))FAIL_GATE(FWG_PAT);
 uint32_t lo,hi;__asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(0x277u));
 (void)hi;if((lo>>24)!=0)FAIL_GATE(FWG_PAT); /* PAT entry 3 must be UC */
 uint64_t*pd=(uint64_t*)(uintptr_t)(tables+8192u+(start>>30)*4096u);
 unsigned slot=(unsigned)((start>>21)&511u);
 if(pd[slot]!=(start|0x83u)&&pd[slot]!=(start|0x9bu))FAIL_GATE(FWG_PAGE);
 /* DMAR discovery is not equivalent to active translation. Map every
  * validated DRHD register region UC; kernel reads GSTS after EBS before
  * allowing ANY bus mastering. Never program VT-d or disable protection.
  * A normal RAM/ACPI overlap or unmappable unit stays fail-closed. */
 for(uint32_t j=0;j<r->dmar_count;j++){
  uint64_t base=r->dmar_units[j],lo=base&~0x1fffffULL,hi=lo+0x200000ULL;
  if(base>=r->resource_min&&base<r->resource_min+r->resource_len)FAIL_GATE(FWG_DMAR_MAP);
  for(uint64_t pos=0;pos<bytes;pos+=stride){
   const MEMDESC*d=(const MEMDESC*)(map+pos);
   uint64_t e=d->physical+d->pages*4096u;
   if(d->pages&&d->physical<hi&&lo<e&&d->type!=0&&d->type!=11)FAIL_GATE(FWG_DMAR_MAP);
  }
  uint64_t *unitpd=(uint64_t*)(uintptr_t)(tables+8192u+(lo>>30)*4096u);
  unsigned unitslot=(unsigned)((lo>>21)&511u);
  if(unitpd[unitslot]!=(lo|0x83u)&&unitpd[unitslot]!=(lo|0x9bu))FAIL_GATE(FWG_DMAR_MAP);
  unitpd[unitslot]=lo|0x9bu;
 }
 pd[slot]=start|0x9bu; /* Present/RW, 2 MiB, PCD/PWT -> UC */
 if(r->dmar_count)r->flags|=FWIFI_DMAR_MAPPED;
 r->flags|=FWIFI_DIRECT;r->reserved=FWG_OK;
 #undef FAIL_GATE
}

/* Inspect only checksum-valid, memory-map-backed ACPI tables. Bounded scan,
 * no AML method execution, no EC I/O, no guessed battery percentage. */
static const uint8_t*power_table(const uint8_t*map,uint64_t bytes,uint64_t stride,uint64_t addr,uint32_t*len){
 if(!table_range(map,bytes,stride,addr,36))return 0;
 const uint8_t*t=(const uint8_t*)(uintptr_t)addr;
 unsigned n=get32(t+4);
 if(n<36||n>0x200000u||!table_range(map,bytes,stride,addr,n)||!sum_ok(t,n))return 0;
 *len=n;return t;
}
uint32_t falcon_uefi_power_probe(ST*st,const uint8_t*map,uint64_t bytes,uint64_t stride){
 if(!st||!st->config||st->nconfig>1024)return 0;
 const struct config_entry*e=st->config;const uint8_t*r=0;
 for(uint64_t i=0;i<st->nconfig;i++)if(equal_bytes(&e[i].guid,&acpi2,16))r=e[i].table;
 if(!table_range(map,bytes,stride,(uint64_t)(uintptr_t)r,36)||!equal_bytes(r,"RSD PTR ",8)||r[15]<2||!sum_ok(r,20))return 0;
 uint32_t rn=get32(r+20);
 if(rn<36||rn>4096||!table_range(map,bytes,stride,(uint64_t)(uintptr_t)r,rn)||!sum_ok(r,rn))return 0;
 uint32_t n=0;const uint8_t*x=power_table(map,bytes,stride,get64(r+24),&n);
 if(!x||!equal_bytes(x,"XSDT",4)||n>65536||(n-36)%8)return 0;
 uint32_t flags=FALCON_POWER_ACPI,budget=8u*1024u*1024u;
 for(unsigned off=36,k=0;off<n&&k<128;off+=8,k++){
  uint32_t len=0;const uint8_t*t=power_table(map,bytes,stride,get64(x+off),&len);
  if(!t||len>budget)continue;
  budget-=len;
  if(equal_bytes(t,"FACP",4)&&len>=44){
   uint64_t addr=len>=148?get64(t+140):0;
   if(!addr)addr=get32(t+40);
   uint32_t dl=0;const uint8_t*d=power_table(map,bytes,stride,addr,&dl);
   if(d&&dl<=budget&&equal_bytes(d,"DSDT",4)){
    budget-=dl;flags|=FALCON_POWER_DSDT|falcon_power_aml_hints(d+36,dl-36);
   }
  }else if(equal_bytes(t,"SSDT",4))flags|=falcon_power_aml_hints(t+36,len-36);
  if(!budget)break;
 }
 return flags;
}

/* UEFI Block I/O media metadata; never call WriteBlocks or Reset.
 * SATA, USB and NVMe paths can be visible even before a native driver exists. */
typedef struct {uint32_t id;uint8_t removable,present,partition,readonly,cache,pad[3];uint32_t block,align;uint64_t last;} BLOCK_MEDIA;
typedef struct {uint64_t revision;BLOCK_MEDIA*media;void*reset,*read,*write,*flush;} BLOCK_IO;
_Static_assert(sizeof(BLOCK_MEDIA)==32,"UEFI Block IO media prefix");
static const GUID block_id=GUID_VAL(0x964e5b21,0x6459,0x11d2,0x8e,0x39,0,0xa0,0xc9,0x69,0x72,0x3b);
static const GUID path_id=GUID_VAL(0x09576e91,0x6d3f,0x11d2,0x8e,0x39,0,0xa0,0xc9,0x69,0x72,0x3b);
static unsigned storage_path_kind(BS*bs,HANDLE handle){
 const uint8_t*p=0;if(((HANDLE_PROTOCOL)bs->f[16])(handle,&path_id,(void**)&p)||!p)return 0;
 unsigned kind=0,at=0;
 for(unsigned i=0;i<32&&at<=508u;i++){
  unsigned len=(unsigned)p[at+2]|((unsigned)p[at+3]<<8);if(len<4||len>512u-at)return 0;
  if(p[at]==0x7f){if(p[at+1]==0xff&&len==4)return kind;return 0;}
  if(p[at]==3){
   if(p[at+1]==0x17)kind=FALCON_DISK_NVME;
   if(p[at+1]==0x12)kind=FALCON_DISK_SATA;
   if(p[at+1]==5||p[at+1]==0x0f||p[at+1]==0x10)kind=FALCON_DISK_USB;
  }
  at+=len;
 }
 return 0;
}
void falcon_uefi_devices_probe(BS*bs,struct falcon_boot_devices*r){
 clear(r,sizeof *r);r->tag.type=FALCON_BOOT_TAG_DEVICES;r->tag.size=sizeof *r;r->version=1;
 if(!bs)return;
 uint64_t n=0;HANDLE*handles=0;
 if(!((LOCATE_HANDLES)bs->f[36])(2,&block_id,0,&n,&handles)&&handles){
  for(uint64_t k=0;k<n&&k<512&&r->count<FALCON_DISKS;k++){
   BLOCK_IO*b=0;if(((HANDLE_PROTOCOL)bs->f[16])(handles[k],&block_id,(void**)&b)||!b||!b->media)continue;
   const BLOCK_MEDIA*m=b->media;
   if(!m->present||m->partition||!m->block||m->last==UINT64_MAX||m->last+1u>UINT64_MAX/m->block)continue;
   struct falcon_boot_disk d={(m->last+1u)*m->block,m->block,storage_path_kind(bs,handles[k]),(m->removable?FALCON_DISK_REMOVABLE:0)|(m->readonly?FALCON_DISK_READONLY:0),m->id};
   if(falcon_disk_valid(&d))r->disk[r->count++]=d;
  }
  ((FREE_POOL)bs->f[6])(handles);
 }
 n=0;handles=0;
 if(((LOCATE_HANDLES)bs->f[36])(2,&pci_id,0,&n,&handles)||!handles)return;
 for(uint64_t k=0;k<n&&k<4096;k++){
  PCI_IO*p=0;uint32_t id,cls,cmd;
  if(((HANDLE_PROTOCOL)bs->f[16])(handles[k],&pci_id,(void**)&p)||!p||!config32(p,0,&id)||!config32(p,8,&cls)||(cls>>16)!=0x0403u||!config32(p,4,&cmd))continue;
  uint64_t seg,bus,dev,fn;if(((GET_LOCATION)p->f[14])(p,&seg,&bus,&dev,&fn)||seg||bus>255||dev>31||fn>7)continue;
  r->hda_flags=FALCON_HDA_FOUND;r->hda_id=id;r->hda_bdf=(uint32_t)((bus<<16)|(dev<<8)|fn);
  /* Read HDA registers only through the firmware PCI IO protocol, while
   * memory decoding is already enabled and the PCI PM state is D0. */
  if(!(cmd&2u)||pm_state(p)!=0)break;
  void*list=0;uint64_t supports=0;
  if(((GET_BAR)p->f[16])(p,0,&supports,&list)||!list)break;
  const uint8_t*q=list;
  int good=q[0]==0x8a&&q[1]==0x2b&&q[2]==0&&q[3]==0&&get64(q+38)>=0x100u;
  ((FREE_POOL)bs->f[6])(list);
  uint16_t cap=0,states=0;uint32_t gctl=0;
  if(good&&!((MEM_READ)p->f[2])(p,1,0,0,1,&cap)&&cap!=0xffffu&&
     !((MEM_READ)p->f[2])(p,2,0,8,1,&gctl)&&(gctl&1u)&&
     !((MEM_READ)p->f[2])(p,1,0,0x0e,1,&states)&&states!=0xffffu){
   r->hda_flags|=FALCON_HDA_REGS;r->hda_gcap=cap;r->hda_states=states&0x7fffu;
  }
  break;
 }
 ((FREE_POOL)bs->f[6])(handles);
}

// EFI battery charging protocol (Microsoft firmware extension).
// Only status/information is invoked. No charge control operation.
typedef struct {void*status,*charge;uint32_t revision,pad;void*info;} BATTERY;
typedef STATUS (*BAT_STATUS)(BATTERY*,uint32_t*,uint32_t*,int32_t*);
typedef STATUS (*BAT_INFO)(BATTERY*,uint32_t*,int32_t*,uint32_t*,int32_t*,uint32_t*,uint32_t*);
typedef STATUS (*LOCATE_PROTOCOL)(const GUID*,void*,void**);
typedef STATUS (*READ_BLOCKS)(BLOCK_IO*,uint32_t,uint64_t,uint64_t,void*);
typedef STATUS (*ALLOC_POOL)(uint32_t,uint64_t,void**);
static const GUID bat_id=GUID_VAL(0x840cb643,0x8198,0x428a,0xa8,0xb3,0xa0,0x72,0xce,0x57,0xcd,0xb9);
static void battery_snapshot(BS*bs,struct falcon_boot_telemetry*t){
 BATTERY*b=0;
 if(((LOCATE_PROTOCOL)bs->f[37])(&bat_id,0,(void**)&b)||!b)return;
 uint32_t pct=0xffffffffu,mv=0,cap=0,usbv=0,usbc=0;int32_t cur=(int32_t)0x80000000u,temp=0;
 STATUS result=1;
 if(b->revision>=0x00010002u&&b->info)result=((BAT_INFO)b->info)(b,&pct,&cur,&mv,&temp,&usbv,&usbc);
 else if(b->revision==0x00010001u&&b->status)result=((BAT_STATUS)b->status)(b,&pct,&cap,&cur);
 if(!result&&pct<=100u){t->battery_flags=FALCON_BAT_VALID;t->battery_percent=pct;t->battery_current=(uint32_t)cur;t->battery_mv=mv;}
}
static uint32_t gpt_crc(const uint8_t*p,uint32_t n){
 uint32_t crc=0xffffffffu;for(uint32_t j=0;j<n;j++){uint8_t b=(j>=16u&&j<20u)?0:p[j];crc^=b;for(unsigned k=0;k<8;k++)crc=(crc>>1)^(0xedb88320u&((uint32_t)0-(crc&1u)));}return ~crc;
}
static uint32_t read_disk_headers(BS*bs,BLOCK_IO*b){
 const BLOCK_MEDIA*m=b->media;if(!m||!m->present||m->partition||!b->read||m->block<512||m->block>65536||m->last<1)return 0;
 uint32_t alignment=m->align;if(alignment<8)alignment=8;if(alignment>65536||(alignment&(alignment-1u)))return 0;
 void*pool=0;if(((ALLOC_POOL)bs->f[5])(4,(uint64_t)m->block+alignment,&pool)||!pool)return 0;
 uint8_t*p=(void*)(((uintptr_t)pool+alignment-1u)&~(uintptr_t)(alignment-1u));uint32_t flags=0;
 if(!((READ_BLOCKS)b->read)(b,m->id,0,m->block,p)){
  flags=FALCON_STORAGE_READ;if(p[510]==0x55&&p[511]==0xaa)flags|=FALCON_STORAGE_MBR;
  if(!((READ_BLOCKS)b->read)(b,m->id,1,m->block,p)&&equal_bytes(p,"EFI PART",8)){
   uint32_t header=get32(p+12);
   if(header>=92&&header<=m->block&&get64(p+24)==1&&get64(p+32)<=m->last&&gpt_crc(p,header)==get32(p+16))flags|=FALCON_STORAGE_GPT;
  }
 }
 ((FREE_POOL)bs->f[6])(pool);return flags;
}
void falcon_uefi_telemetry_probe(BS*bs,struct falcon_boot_telemetry*t){
 clear(t,sizeof *t);t->tag.type=FALCON_BOOT_TAG_TELEMETRY;t->tag.size=sizeof *t;t->version=1;if(!bs)return;
 battery_snapshot(bs,t);
 uint64_t n=0;HANDLE*handles=0;
 if(!((LOCATE_HANDLES)bs->f[36])(2,&pci_id,0,&n,&handles)&&handles){
  for(uint64_t k=0;k<n&&k<4096;k++){
   PCI_IO*p=0;uint32_t id,cls;
   if(((HANDLE_PROTOCOL)bs->f[16])(handles[k],&pci_id,(void**)&p)||!p||!config32(p,0,&id)||!config32(p,8,&cls))continue;
   if(falcon_vmd_id(id))t->vmd_count++;
   if((cls>>8)!=0x010802u||t->endpoint_count>=FALCON_VMD_MAX)continue;
   uint64_t seg,bus,dev,fn;if(((GET_LOCATION)p->f[14])(p,&seg,&bus,&dev,&fn)||seg>65535||bus>255||dev>31||fn>7)continue;
   t->endpoint[t->endpoint_count++]=(struct falcon_vmd_endpoint){id,(uint32_t)((bus<<16)|(dev<<8)|fn),(uint32_t)seg,cls>>8};
  }
  ((FREE_POOL)bs->f[6])(handles);
 }
 n=0;handles=0;
 if(!((LOCATE_HANDLES)bs->f[36])(2,&block_id,0,&n,&handles)&&handles){
  uint32_t index=0;
  for(uint64_t k=0;k<n&&k<512&&index<FALCON_DISKS;k++){
   BLOCK_IO*b=0;if(((HANDLE_PROTOCOL)bs->f[16])(handles[k],&block_id,(void**)&b)||!b||!b->media)continue;
   const BLOCK_MEDIA*m=b->media;
   if(!m->present||m->partition||!m->block||m->last==UINT64_MAX||m->last+1u>UINT64_MAX/m->block)continue;
   struct falcon_boot_disk d={(m->last+1u)*m->block,m->block,storage_path_kind(bs,handles[k]),(m->removable?FALCON_DISK_REMOVABLE:0)|(m->readonly?FALCON_DISK_READONLY:0),m->id};
   if(falcon_disk_valid(&d)){t->disk_read_flags[index++]=read_disk_headers(bs,b);}
  }
  ((FREE_POOL)bs->f[6])(handles);
 }
}

/* Retain only a firmware-allocated, identity-mapped common buffer. */
static void hda_clear_record(struct falcon_hda_dma*r){
 clear(r,sizeof *r);r->tag.type=FALCON_BOOT_TAG_HDA;r->tag.size=sizeof *r;r->version=1;
}
void falcon_uefi_hda_alloc(BS*bs,struct falcon_hda_dma*r){
 hda_clear_record(r);if(!bs)return;
 uint64_t n=0;HANDLE*handles=0;if(((LOCATE_HANDLES)bs->f[36])(2,&pci_id,0,&n,&handles)||!handles)return;
 PCI_IO*p=0;uint32_t id=0,cmd=0,bdf=0;
 for(uint64_t i=0;i<n&&i<4096;i++){
  PCI_IO*q=0;uint32_t ident,cls,c;
  if(((HANDLE_PROTOCOL)bs->f[16])(handles[i],&pci_id,(void**)&q)||!q||!config32(q,0,&ident)||!config32(q,8,&cls)||(cls>>16)!=0x0403u)continue;
  if(p){p=0;break;}uint64_t seg,bus,dev,fn;
  if(!config32(q,4,&c)||((GET_LOCATION)q->f[14])(q,&seg,&bus,&dev,&fn)||seg||bus>255||dev>31||fn>7)continue;
  p=q;id=ident;cmd=c;bdf=(uint32_t)((bus<<16)|(dev<<8)|fn);
 }
 if(!p||(cmd&4u)||!(cmd&2u)||pm_state(p)!=0)goto done;
 uint32_t low=0,high=0;if(!config32(p,0x10,&low)||!low||low==0xffffffffu||(low&1u))goto done;
 if((low&6u)==4u&&!config32(p,0x14,&high))goto done;
 uint64_t bar=((uint64_t)high<<32)|(low&~15u),supported=0;void*res=0;
 if(((GET_BAR)p->f[16])(p,0,&supported,&res)||!res)goto done;
 const uint8_t*q=res;uint64_t len=0;
 if(q[0]==0x8a&&q[1]==0x2b&&q[2]==0&&q[3]==0&&get64(q+14)==bar&&!get64(q+30))len=get64(q+38);
 ((FREE_POOL)bs->f[6])(res);
 if(bar<0x10000000ull||bar>=0x100000000ull||(bar&4095u)||len<4096u||len>0x200000u||len>0x100000000ull-bar||((bar&0x1fffffu)+len)>0x200000u)goto done;
 void*cpu=0,*map=0;uint64_t bytes=FALCON_HDA_DMA_BYTES,device=0;
 if(((ALLOC_DMA)p->f[11])(p,0,4,32,&cpu,0)||!cpu)goto done;
 if(((MAP_DMA)p->f[9])(p,2,cpu,&bytes,&device,&map)){((FREE_DMA)p->f[12])(p,32,cpu);goto done;}
 if(((UNMAP_DMA)p->f[10])(p,map))goto done; /* no live mapping token */
 uint64_t phys=(uint64_t)(uintptr_t)cpu;
 if(phys!=device||bytes!=FALCON_HDA_DMA_BYTES||phys<0x100000u||(phys&4095u)||phys>0x100000000ull-bytes){((FREE_DMA)p->f[12])(p,32,cpu);goto done;}
 clear(cpu,bytes);r->id=id;r->bdf=bdf;r->bar=bar;r->bar_bytes=len;r->dma=phys;r->dma_bytes=(uint32_t)bytes;
done: ((FREE_POOL)bs->f[6])(handles);
}
static int hda_map_uc(const uint8_t*map,uint64_t bytes,uint64_t stride,uint64_t tables,uint64_t base){
 if(base<0x100000u||base>=0x100000000ull)return 0;
 uint64_t lo=base&~0x1fffffull,hi=lo+0x200000ull;
 for(uint64_t at=0;at<bytes;at+=stride){
  const MEMDESC*d=(const MEMDESC*)(map+at);
  if(d->pages>UINT64_MAX/4096u||d->physical>UINT64_MAX-d->pages*4096u)return 0;
  if(d->physical<hi&&lo<d->physical+d->pages*4096u&&d->type!=0&&d->type!=11)return 0;
 }
 uint64_t*pd=(uint64_t*)(uintptr_t)(tables+8192u+(lo>>30)*4096u);
 unsigned slot=(unsigned)((lo>>21)&511u);if(pd[slot]!=(lo|0x83u)&&pd[slot]!=(lo|0x9bu))return 0;
 pd[slot]=lo|0x9bu;return 1;
}
void falcon_uefi_hda_admit(ST*st,const uint8_t*map,uint64_t bytes,uint64_t stride,uint64_t tables,struct falcon_hda_dma*r){
 if(!r->dma||!tables||tables>=0x100000000ull-24576||stride<sizeof(MEMDESC)||bytes%stride){hda_clear_record(r);return;}
 struct falcon_wifi_boot_record topology={0};
 if(dma_topology(st,map,bytes,stride,&topology)!=1||topology.dmar_count>FALCON_HDA_DMAR_MAX){hda_clear_record(r);return;}
 uint32_t eax=1,b,c,d;__asm__ volatile("cpuid":"+a"(eax),"=b"(b),"=c"(c),"=d"(d));if(!(d&(1u<<16))){hda_clear_record(r);return;}
 uint32_t lo,hi;__asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(0x277u));(void)hi;
 if((lo>>24)!=0||!hda_map_uc(map,bytes,stride,tables,r->bar)){hda_clear_record(r);return;}
 for(uint32_t j=0;j<topology.dmar_count;j++){
  if(!hda_map_uc(map,bytes,stride,tables,topology.dmar_units[j])){hda_clear_record(r);return;}
  r->dmar[j]=topology.dmar_units[j];
 }
 r->dmar_count=topology.dmar_count;r->flags=FALCON_HDA_DIRECT;
 if(!falcon_hda_valid(r))hda_clear_record(r);
}
