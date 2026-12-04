#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "pci_match.h"
int main(void){
 assert(!strcmp(fpci_family(0x010802),"NVMe"));
 assert(!strcmp(fpci_family(0x010601),"SATA AHCI"));
 assert(!strcmp(fpci_family(0x0c0300),"USB UHCI"));
 assert(!strcmp(fpci_family(0x0c0310),"USB OHCI"));
 assert(!strcmp(fpci_family(0x0c0320),"USB EHCI"));
 assert(!strcmp(fpci_family(0x0c0330),"USB xHCI"));
 assert(fpci_usb_controller(0x0c03fe)&&!fpci_usb_controller(0x0c0500));
 assert(!strcmp(fpci_family(0x028000),"Other network/Wi-Fi candidate"));
 assert(!strcmp(fpci_vendor(0x000114c3),"MediaTek"));
 assert(!strcmp(fpci_vendor(0x0001168c),"Qualcomm"));
 assert(!strcmp(fpci_vendor(0x000114e4),"Broadcom"));
 assert(!strcmp(fpci_profile(0x10d38086,0x020000),"QEMU TCG path"));
 assert(!strcmp(fpci_profile(0x100c8086,0x020000),"QEMU TCG path"));
 assert(!strcmp(fpci_profile(0x100f8086,0x020000),"QEMU TCG path"));
 assert(!strcmp(fpci_profile(0x812510ec,0x020000),"Driver needed"));
 assert(!strcmp(fpci_profile(0xb72310ec,0x028000),"RTL8723BE experimental"));
 assert(!strcmp(fpci_profile(0xb72310ec,0x030000),"Driver needed"));
 assert(!strcmp(fpci_profile(0x12348086,0x0c0330),"Controller discovery only"));
 puts("PASS vendor-independent PCI class matching, USB families and truthful driver admission labels");
 return 0;
}
