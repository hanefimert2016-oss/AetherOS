#ifndef FALCON_BOOT_ABI_H
#define FALCON_BOOT_ABI_H
/* Private FalconBoot firmware-to-kernel ABI, x86_64. All addresses are
 * physical and identity mapped. No external bootloader header or magic. */
#define FALCON_BOOT_MAGIC 0x46424f54
#define FALCON_BOOT_ABI_VERSION 1
#define FALCON_BOOT_MAX_BYTES 32768
#define FALCON_BOOT_TAG_END 0
#define FALCON_BOOT_TAG_FB 0x46420001
#define FALCON_BOOT_TAG_MEMORY 0x46420002
#define FALCON_BOOT_TAG_POWER 0x46420003
#define FALCON_BOOT_TAG_DEVICES 0x46420004
#define FALCON_BOOT_TAG_TELEMETRY 0x46420005
#define FALCON_BOOT_TAG_HDA 0x46420006
#define FALCON_HDA_DMA_BYTES (32u*4096u)
#define FALCON_HDA_DIRECT 1u
#define FALCON_HDA_DMAR_MAX 8u
#define FALCON_BAT_VALID 1u
#define FALCON_VMD_MAX 8u
#define FALCON_STORAGE_READ 1u
#define FALCON_STORAGE_MBR 2u
#define FALCON_STORAGE_GPT 4u
#define FALCON_STORAGE_VMD_PATH 8u
#define FALCON_DISKS 8u
#define FALCON_DISK_OTHER 0u
#define FALCON_DISK_SATA 1u
#define FALCON_DISK_NVME 2u
#define FALCON_DISK_USB 3u
#define FALCON_DISK_REMOVABLE 1u
#define FALCON_DISK_READONLY 2u
#define FALCON_HDA_FOUND 1u
#define FALCON_HDA_REGS 2u
#define FALCON_POWER_ACPI 1u
#define FALCON_POWER_DSDT 2u
#define FALCON_POWER_BAT_HINT 4u
#define FALCON_POWER_EC_HINT 8u
#define FALCON_POWER_FLAGS 15u
#ifndef __ASSEMBLER__
typedef __UINT8_TYPE__ fb_u8;
typedef __UINT16_TYPE__ fb_u16;
typedef __UINT32_TYPE__ fb_u32;
typedef __UINT64_TYPE__ fb_u64;
struct falcon_boot_header {fb_u32 total,version;};
struct falcon_boot_tag {fb_u32 type,size;};
struct falcon_boot_power {struct falcon_boot_tag tag;fb_u32 version,flags;};
/* Firmware observation, never runtime I/O permission or proof of a driver. */
struct falcon_boot_disk {fb_u64 bytes;fb_u32 block,kind,flags,media_id;};
struct falcon_boot_devices {struct falcon_boot_tag tag;fb_u32 version,count,hda_flags,hda_id,hda_bdf,hda_gcap,hda_states,reserved;struct falcon_boot_disk disk[FALCON_DISKS];};
/* Boot-time measurements only, never live ACPI data or runtime DMA permission. */
struct falcon_hda_dma {
 struct falcon_boot_tag tag;
 fb_u32 version,flags,id,bdf;
 fb_u64 bar,bar_bytes,dma;
 fb_u32 dma_bytes,dmar_count;
 fb_u64 dmar[FALCON_HDA_DMAR_MAX];
};
_Static_assert(sizeof(struct falcon_hda_dma)==120,"HDA DMA handoff ABI");
static inline int falcon_hda_valid(const struct falcon_hda_dma*d){
 if(!d||d->version!=1||d->flags&~FALCON_HDA_DIRECT||d->dmar_count>FALCON_HDA_DMAR_MAX)return 0;
 if(!d->flags)return !d->dma&&!d->bar&&!d->dma_bytes&&!d->dmar_count;
 if(!d->id||(d->id&65535u)==65535u||(d->bdf&0xff00e0f8u)||d->bar<0x10000000ull||d->bar>=0x100000000ull||d->bar_bytes<4096u||d->bar_bytes>0x200000u||d->bar_bytes>0x100000000ull-d->bar||(d->bar&4095u)||
  d->dma<0x100000u||(d->dma&4095u)||d->dma_bytes!=FALCON_HDA_DMA_BYTES||d->dma>0x100000000ull-d->dma_bytes)return 0;
 if(d->bar<d->dma+d->dma_bytes&&d->dma<d->bar+d->bar_bytes)return 0;
 for(fb_u32 i=0;i<d->dmar_count;i++)if(d->dmar[i]<0x100000u||d->dmar[i]>0xfffff000ull||(d->dmar[i]&4095u))return 0;
 return 1;
}
struct falcon_vmd_endpoint {fb_u32 id,bdf,segment,cls;};
struct falcon_boot_telemetry {
 struct falcon_boot_tag tag;
 fb_u32 version,battery_flags,battery_percent,battery_current,battery_mv,vmd_count,endpoint_count,reserved;
 fb_u32 disk_read_flags[FALCON_DISKS];
 struct falcon_vmd_endpoint endpoint[FALCON_VMD_MAX];
};
_Static_assert(sizeof(struct falcon_boot_telemetry)==200,"Telemetry ABI");
static inline int falcon_vmd_id(fb_u32 id){
 if((id&65535u)!=0x8086u)return 0;
 switch(id>>16){case 0x201d:case 0x28c0:case 0x28c1:case 0x467f:case 0x4c3d:case 0xa77f:case 0x7d0b:case 0xad0b:case 0x9a0b:case 0xb60b:case 0xb06f:case 0xb07f:case 0xd70b:case 0xd73b:return 1;default:return 0;}
}
static inline int falcon_telemetry_valid(const struct falcon_boot_telemetry*t){
 if(!t||t->version!=1||t->reserved||t->battery_flags&~FALCON_BAT_VALID||t->vmd_count>4096u||t->endpoint_count>FALCON_VMD_MAX)return 0;
 if(t->battery_flags&&t->battery_percent>100u)return 0;
 if(!t->battery_flags&&(t->battery_percent||t->battery_current||t->battery_mv))return 0;
 for(fb_u32 i=0;i<FALCON_DISKS;i++){
  fb_u32 f=t->disk_read_flags[i];if(f&~15u)return 0;
  if((f&(FALCON_STORAGE_MBR|FALCON_STORAGE_GPT))&&!(f&FALCON_STORAGE_READ))return 0;
 }
 for(fb_u32 i=0;i<t->endpoint_count;i++){const struct falcon_vmd_endpoint*e=&t->endpoint[i];
  if((e->id&65535u)==65535u||!e->id||e->segment>65535u||(e->bdf&0xff00e0f8u)||e->cls!=0x010802u)return 0;
 }
 return 1;
}
_Static_assert(sizeof(struct falcon_boot_disk)==24,"Disk observation ABI");
_Static_assert(sizeof(struct falcon_boot_devices)==232,"Device observation ABI");
static inline int falcon_disk_valid(const struct falcon_boot_disk*d){
 return d->bytes&&d->block>=512u&&d->block<=65536u&&!(d->block&(d->block-1u))&&!(d->bytes%d->block)&&d->kind<=FALCON_DISK_USB&&!(d->flags&~3u);
}
static inline int falcon_devices_valid(const struct falcon_boot_devices*d){
 if(d->version!=1||d->count>FALCON_DISKS||d->reserved||d->hda_flags&~3u||
    ((d->hda_flags&FALCON_HDA_REGS)&&!(d->hda_flags&FALCON_HDA_FOUND))||
    d->hda_gcap>65535u||d->hda_states>32767u)return 0;
 for(fb_u32 i=0;i<d->count;i++)if(!falcon_disk_valid(&d->disk[i]))return 0;
 return 1;
}
/* Read-only AML identifier hints, not interpreted AML, battery presence,
 * state of charge, or permission to access EC registers. */
static inline fb_u32 falcon_power_aml_hints(const fb_u8*p,fb_u32 n){
 fb_u32 flags=0;
 if(!p||n>0x200000u)return 0;
 for(fb_u32 i=0;i<n;i++){
  if(n-i<6||p[i]!=8||p[i+1]!='_'||p[i+2]!='H'||p[i+3]!='I'||p[i+4]!='D')continue;
  if(p[i+5]==0x0c&&n-i>=10&&p[i+6]==0x41&&p[i+7]==0xd0&&p[i+8]==0x0c){
   if(p[i+9]==0x0a)flags|=FALCON_POWER_BAT_HINT;
   if(p[i+9]==0x09)flags|=FALCON_POWER_EC_HINT;
  }
  if(p[i+5]==0x0d&&n-i>=14&&p[i+6]=='P'&&p[i+7]=='N'&&p[i+8]=='P'&&p[i+9]=='0'&&p[i+10]=='C'&&p[i+11]=='0'&&p[i+13]==0){
   if(p[i+12]=='A')flags|=FALCON_POWER_BAT_HINT;
   if(p[i+12]=='9')flags|=FALCON_POWER_EC_HINT;
  }
 }
 return flags;
}
struct falcon_boot_fb {
 struct falcon_boot_tag tag; fb_u64 addr;
 fb_u32 pitch,width,height; fb_u8 bpp,format; fb_u16 reserved;
 fb_u8 red_shift,red_bits,green_shift,green_bits,blue_shift,blue_bits,pad[2];
};
struct falcon_boot_mmap {struct falcon_boot_tag tag;fb_u32 entry_size,entry_version;};
struct falcon_boot_region {fb_u64 base,length;fb_u32 type,reserved;};
_Static_assert(sizeof(struct falcon_boot_fb)==40,"FalconBoot framebuffer ABI");
_Static_assert(sizeof(struct falcon_boot_mmap)==16,"FalconBoot map ABI");
_Static_assert(sizeof(struct falcon_boot_region)==24,"FalconBoot region ABI");
static inline int falcon_boot_validate(const void *data,fb_u32 available){
 if(!data||available<16||((__UINTPTR_TYPE__)data&7))return 0;
 const struct falcon_boot_header*h=data;fb_u32 total=h->total;
 if(h->version!=FALCON_BOOT_ABI_VERSION||total<16||total>available||
    total>FALCON_BOOT_MAX_BYTES||(total&7))return 0;
 const fb_u8*p=data;unsigned fb=0,mm=0,power=0,devices=0,telemetry=0,hda=0;
 for(fb_u32 off=8;off<total;){
  if(total-off<8)return 0;
  const struct falcon_boot_tag*t=(const void*)(p+off);
  if(t->size<8||t->size>total-off)return 0;
  fb_u32 step=(t->size+7u)&~7u;
  if(step>total-off)return 0;
  if(t->type==FALCON_BOOT_TAG_END)return t->size==8&&off+8==total&&fb==1&&mm==1;
  if(t->type==FALCON_BOOT_TAG_FB){
   if(fb++||t->size!=sizeof(struct falcon_boot_fb))return 0;
   const struct falcon_boot_fb*f=(const void*)t;
   if(f->width<1024||f->height<768||f->width>2560||f->height>1440||
      f->bpp!=32||f->format!=1||f->pitch<f->width*4u||(f->pitch&3)||
      f->red_shift!=16||f->green_shift!=8||f->blue_shift!=0||
      f->red_bits!=8||f->green_bits!=8||f->blue_bits!=8||
      !f->addr||f->addr>=0x100000000ULL||
      (fb_u64)f->pitch*f->height>0x100000000ULL-f->addr)return 0;
  }else if(t->type==FALCON_BOOT_TAG_POWER){
   if(power++||t->size!=sizeof(struct falcon_boot_power))return 0;
   const struct falcon_boot_power*pwr=(const void*)t;
   if(pwr->version!=1||(pwr->flags&~FALCON_POWER_FLAGS))return 0;
   if((pwr->flags&~FALCON_POWER_ACPI)&&!(pwr->flags&FALCON_POWER_ACPI))return 0;
  }else if(t->type==FALCON_BOOT_TAG_DEVICES){
   if(devices++||t->size!=sizeof(struct falcon_boot_devices)||!falcon_devices_valid((const void*)t))return 0;
  }else if(t->type==FALCON_BOOT_TAG_TELEMETRY){
   if(telemetry++||t->size!=sizeof(struct falcon_boot_telemetry)||!falcon_telemetry_valid((const void*)t))return 0;
  }else if(t->type==FALCON_BOOT_TAG_HDA){
   if(hda++||t->size!=sizeof(struct falcon_hda_dma)||!falcon_hda_valid((const void*)t))return 0;
  }else if(t->type==FALCON_BOOT_TAG_MEMORY){
   if(mm++||t->size<sizeof(struct falcon_boot_mmap)+sizeof(struct falcon_boot_region))return 0;
   const struct falcon_boot_mmap*m=(const void*)t;
   if(m->entry_size!=sizeof(struct falcon_boot_region)||m->entry_version||
      (t->size-sizeof(*m))%sizeof(struct falcon_boot_region))return 0;
   for(fb_u32 i=sizeof(*m);i<t->size;i+=sizeof(struct falcon_boot_region)){
    const struct falcon_boot_region*r=(const void*)(p+off+i);
    if(!r->length||r->base>~(fb_u64)0-r->length||r->type<1||r->type>5)return 0;
   }
  }
  off+=step;
 }
 return 0;
}
#endif
#endif
