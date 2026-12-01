#ifndef FALCON_UEFI_WIFI_PROBE_H
#define FALCON_UEFI_WIFI_PROBE_H
#include "uefi.h"
#include "../../drivers/rtl8723be_boot_record.h"
void falcon_uefi_wifi_probe(BS *, struct falcon_wifi_boot_record *);
#endif
