#include "falcon.h"
#include "rtl8723be_boot_record.h"
#include "rtl8723be_native.h"
static struct falcon_wifi_boot_record record;
static bool valid;
const struct falcon_wifi_boot_record *falcon_wifi_boot_evidence(void){return valid?&record:0;}
static int read_vtd_status(void*ctx,fd_u64 addr,fd_u32*out){
 (void)ctx;
 if(!out||addr>=0x100000000ULL||(addr&3u))return 0;
 *out=*(const volatile u32*)(uintptr_t)addr;return 1;
}
int falcon_wifi_dma_recheck(void){
 if(!valid||!(record.flags&FWIFI_DIRECT))return 0;
 if(!record.dmar_count)return !(record.flags&FWIFI_DMAR_MAPPED);
 record.flags&=~FWIFI_DMAR_INACTIVE;
 int status=(record.flags&FWIFI_DMAR_MAPPED)?
    falcon_dmar_status(record.dmar_units,record.dmar_count,read_vtd_status,0):FDM_UNKNOWN;
 if(status==FDM_INACTIVE){record.flags|=FWIFI_DMAR_INACTIVE;return 1;}
 record.flags&=~FWIFI_DIRECT;
 record.reserved=status==FDM_ACTIVE?FWG_DMAR_ACTIVE:FWG_DMAR_UNKNOWN;
 return 0;
}
void falcon_wifi_boot_record_take(const void*p,u32 n){
 if(!p||n!=sizeof record)return;
 struct falcon_wifi_boot_record copy;k_memcpy(&copy,p,sizeof copy);
 if(copy.version!=FALCON_WIFI_BOOT_VERSION)return;
 record=copy;valid=true;
 if(record.flags&FWIFI_DIRECT)(void)falcon_wifi_dma_recheck();
}
const char *falcon_wifi_admission_status(void){
 if(!valid)return "No boot evidence";
 if(!(record.flags&FWIFI_PROBED))return "Restart and press W for Wi-Fi probe";
 if(record.flags&FWIFI_DIRECT)return (record.flags&FWIFI_DMAR_INACTIVE)?"VT-d inactive; native DMA admitted":"Native PCI/DMA admitted";
 switch(record.reserved){
  case FWG_NO_CARD:return "UEFI: RTL8723BE not found";
  case FWG_MULTIPLE:return "Multiple matching Wi-Fi cards";
  case FWG_OWNER:return "PCI bus master already active";
  case FWG_POWER:return "PCI device not in D0 power state";
  case FWG_BAR:return "PCI BAR resource not validated";
  case FWG_DMA_MAP:return "UEFI DMA mapping unavailable";
  case FWG_DMA_RELEASE:return "UEFI DMA release failed";
  case FWG_DMA_ADDRESS:return "DMA32 / identity mapping unavailable";
  case FWG_TABLES:return "Boot memory map or page tables invalid";
  case FWG_ACPI:return "ACPI DMA topology not validated";
  case FWG_REMAPPER:return "Unsupported IOMMU topology";
  case FWG_DMAR_MAP:return "VT-d register mapping not safe";
  case FWG_DMAR_ACTIVE:return "VT-d translation ACTIVE; IOMMU driver needed";
  case FWG_DMAR_UNKNOWN:return "VT-d state could not be verified";
  case FWG_MMIO_ALIAS:return "MMIO overlaps reserved or normal RAM";
  case FWG_PAT:return "Uncached MMIO attribute unavailable";
  case FWG_PAGE:return "MMIO page table mismatch";
  default:return "Native DMA admission unavailable";
 }
}
static void add(char*out,u32 cap,const char*s){
 u32 n=(u32)k_strlen(out);if(n>=cap)return;
 while(*s&&n+1<cap)out[n++]=*s++;
 out[n]=0;
}
static void hex(char*out,u32 cap,u64 v){
 char t[17];unsigned i=16;t[16]=0;do{t[--i]="0123456789abcdef"[v&15];v>>=4;}while(v&&i);
 add(out,cap,"0x");add(out,cap,t+i);
}
static void field(char*out,u32 cap,const char*label,u64 v){add(out,cap,label);hex(out,cap,v);add(out,cap,"\n");}
void falcon_wifi_boot_report(char*out,u32 cap){
 if(!out||!cap)return;
 out[0]=0;
 add(out,cap,"RTL8723BE hardware bring-up (not connected)\n");
 if(!valid){add(out,cap,"No FalconBoot PCI-I/O evidence.\n");return;}
 if(!(record.flags&FWIFI_FOUND)){add(out,cap,"PCI-I/O: no matching physical RTL8723BE.\n");return;}
 field(out,cap,"PCI BDF: ",record.bdf);field(out,cap,"Subsystem: ",record.subsystem);
 field(out,cap,"PCI command: ",record.command);field(out,cap,"Revision: ",record.revision);
 field(out,cap,"PM state: ",record.pm_state);field(out,cap,"Probe flags: ",record.flags);
 field(out,cap,"DMAR unit count: ",record.dmar_count);
 if(record.flags&FWIFI_MULTIPLE){add(out,cap,"Multiple cards: refusing ownership.\n");return;}
 if(record.flags&FWIFI_BAR){field(out,cap,"BAR resource min: ",record.resource_min);field(out,cap,"BAR resource length: ",record.resource_len);field(out,cap,"BAR translation: ",record.translation);}
 if(record.flags&FWIFI_MMIO_READ){field(out,cap,"SYS_CFG: ",record.sys_cfg);field(out,cap,"MCUFWDL: ",record.firmware_status);add(out,cap,record.mac_valid?"MAC valid in chip registers.\n":"MAC not initialized.\n");}
 if(record.flags&FWIFI_DMA_MAP){field(out,cap,"UEFI DMA CPU: ",record.dma_cpu);field(out,cap,"UEFI DMA device: ",record.dma_device);field(out,cap,"UEFI DMA bytes: ",record.dma_len);add(out,cap,(record.flags&FWIFI_DMA_UNMAPPED)?"UEFI mapping released before handoff.\n":"UEFI unmap failed; no DMA permitted.\n");}
 else add(out,cap,"UEFI common-buffer mapping unavailable.\n");
 add(out,cap,(record.flags&FWIFI_DIRECT)?"Native DMA/uncached BAR admission passed.\n":"Native DMA admission refused.\n");
 add(out,cap,falcon_wifi_admission_status());add(out,cap,"\n");
 add(out,cap,"Boot probe itself did not enable bus mastering.\n");
 add(out,cap,"Runtime radio: ");add(out,cap,falcon_rtl_native_status());add(out,cap,"\n");
 const char*stop=falcon_rtl_native_stop_detail();
 if(stop&&*stop){add(out,cap,stop);add(out,cap,"\n");}
 struct falcon_rtl_rx_stats st;
 if(falcon_rtl_native_rx_stats(&st)){
  field(out,cap,"TX submitted: ",st.tx_submitted);field(out,cap,"TX DMA completed: ",st.tx_completed);
  field(out,cap,"AUTH RX: ",st.auth_rx);field(out,cap,"RX good: ",st.good);
  field(out,cap,"RX dropped: ",st.dropped);field(out,cap,"RX RDU: ",st.rx_rdu);
 }
 struct falcon_wifi_station*sta=falcon_rtl_native_station();
 if(sta){add(out,cap,"Station: ");add(out,cap,falcon_station_error_text(sta));add(out,cap,"\n");}
}
