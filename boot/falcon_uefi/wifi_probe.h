#ifndef FALCON_UEFI_WIFI_PROBE_H
#define FALCON_UEFI_WIFI_PROBE_H
#include "uefi.h"
#include "../falcon_boot_abi.h"
#include "../../drivers/rtl8723be_boot_record.h"
void falcon_uefi_wifi_probe(BS *, struct falcon_wifi_boot_record *);
void falcon_uefi_wifi_direct(ST*,const uint8_t*,uint64_t,uint64_t,uint64_t,struct falcon_wifi_boot_record*);
uint32_t falcon_uefi_power_probe(ST*,const uint8_t*,uint64_t,uint64_t);
void falcon_uefi_devices_probe(BS*,struct falcon_boot_devices*);
void falcon_uefi_telemetry_probe(BS*,struct falcon_boot_telemetry*);
void falcon_uefi_hda_alloc(BS*,struct falcon_hda_dma*);
void falcon_uefi_hda_admit(ST*,const uint8_t*,uint64_t,uint64_t,uint64_t,struct falcon_hda_dma*);
#endif
