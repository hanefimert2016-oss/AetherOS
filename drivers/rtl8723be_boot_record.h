#ifndef FALCON_RTL8723BE_BOOT_RECORD_H
#define FALCON_RTL8723BE_BOOT_RECORD_H
/* Observation only: a released firmware DMA mapping is NOT a live kernel mapping. */
#define FALCON_WIFI_BOOT_TAG 0xfac023beu
#include "falcon_dmar.h"
#define FALCON_WIFI_BOOT_VERSION 2u
#define FWIFI_FOUND 1u
#define FWIFI_BAR 2u
#define FWIFI_MMIO_READ 4u
#define FWIFI_DMA_MAP 8u
#define FWIFI_DMA_UNMAPPED 16u
#define FWIFI_DMA_FREED 32u
#define FWIFI_MULTIPLE 64u
#define FWIFI_DMA32 128u
#define FWIFI_PM_D0 256u
/* Boot-owned page tables mark this BAR uncached. ACPI remappers absent and
 * firmware reported a released identity-mapped DMA32 common buffer. */
#define FWIFI_DIRECT 512u
#define FWIFI_PROBED 1024u
#define FWIFI_DMAR_MAPPED 2048u
#define FWIFI_DMAR_INACTIVE 4096u
/* Reason code in the previously reserved word; same 96-byte boot ABI. */
enum falcon_wifi_gate {
 FWG_OK=0,FWG_SKIPPED,FWG_NO_CARD,FWG_MULTIPLE,FWG_OWNER,
 FWG_POWER,FWG_BAR,FWG_DMA_MAP,FWG_DMA_RELEASE,FWG_DMA_ADDRESS,
 FWG_TABLES,FWG_ACPI,FWG_REMAPPER,FWG_MMIO_ALIAS,FWG_PAT,FWG_PAGE,
 FWG_DMAR_MAP,FWG_DMAR_ACTIVE,FWG_DMAR_UNKNOWN
};
struct falcon_wifi_boot_record {
 __UINT32_TYPE__ version,flags,bdf,subsystem,command,revision,bar_index,pm_state;
 __UINT64_TYPE__ resource_min,resource_len,translation,dma_cpu,dma_device,dma_len;
 __UINT32_TYPE__ sys_cfg,firmware_status,mac_valid,reserved;
 __UINT32_TYPE__ dmar_count,dmar_pad;
 __UINT64_TYPE__ dmar_units[FALCON_DMAR_MAX];
};
_Static_assert(sizeof(struct falcon_wifi_boot_record)==168,"wifi boot ABI v2");
const struct falcon_wifi_boot_record *falcon_wifi_boot_evidence(void);
const char *falcon_wifi_admission_status(void);
int falcon_wifi_dma_recheck(void);
#endif
