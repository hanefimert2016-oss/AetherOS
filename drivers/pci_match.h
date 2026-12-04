#ifndef FALCON_PCI_MATCH_H
#define FALCON_PCI_MATCH_H
/* PCI class-code discovery is not driver binding or DMA admission. */
#include "falcon.h"
static inline const char *fpci_vendor(u32 id){
 switch(id&65535u){
 case 0x8086:return "Intel";case 0x1022:return "AMD";case 0x1002:return "AMD/ATI";
 case 0x10ec:return "Realtek";case 0x10de:return "NVIDIA";
 case 0x168c:case 0x17cb:return "Qualcomm";case 0x1969:return "Atheros";
 case 0x14c3:return "MediaTek";case 0x14e4:return "Broadcom";
 case 0x1af4:return "VirtIO";case 0x1234:return "QEMU";
 case 0x1b21:return "ASMedia";case 0x1033:return "NEC";case 0x1106:return "VIA";
 case 0x1d6a:return "Aquantia";case 0x1b4b:return "Marvell";
 default:return "Unknown vendor";
 }
}
static inline const char *fpci_family(u32 cls){
 switch(cls&0xffffffu){
 case 0x010601:return "SATA AHCI";case 0x010802:return "NVMe";
 case 0x0c0300:return "USB UHCI";case 0x0c0310:return "USB OHCI";
 case 0x0c0320:return "USB EHCI";case 0x0c0330:return "USB xHCI";
 }
 switch((cls>>8)&65535u){
 case 0x0101:return "IDE/ATA";case 0x0104:return "RAID/storage controller";
 case 0x0106:return "SATA controller";case 0x0108:return "NVM controller";
 case 0x0200:return "Ethernet";case 0x0280:return "Other network/Wi-Fi candidate";
 case 0x0401:return "AC97/multimedia audio";case 0x0403:return "HD Audio";
 case 0x0300:return "VGA/display";case 0x0302:return "3D controller";
 case 0x0805:return "SD host";case 0x0c03:return "Other USB controller";
 case 0x0c05:return "SMBus";case 0x0c80:return "Other serial bus controller";
 case 0x1180:return "Signal-processing controller";
 }
 switch((cls>>16)&255u){
 case 1:return "Storage";case 2:return "Network";case 3:return "Display";
 case 4:return "Multimedia";case 6:return "Bridge";case 8:return "System peripheral";
 case 9:return "Input controller";case 12:return "Serial bus";default:return "Other";
 }
}
static inline bool fpci_usb_controller(u32 cls){return ((cls>>8)&65535u)==0x0c03u;}
static inline const char *fpci_profile(u32 id,u32 cls){
 if((cls>>8)==0x0200u&&(id==0x813910ecu||id==0x100e8086u||id==0x100c8086u||id==0x100f8086u||id==0x10d38086u))return "QEMU TCG path";
 if((cls>>8)==0x0280u&&id==0xb72310ecu)return "RTL8723BE experimental";
 if((cls>>8)==0x0403u)return "HDA admission required";
 if(id==0x24158086u&&(cls>>8)==0x0401u)return "QEMU AC97 path";
 if(cls==0x010802u||cls==0x010601u)return "Firmware storage / probe";
 if(fpci_usb_controller(cls))return "Controller discovery only";
 return "Driver needed";
}
#endif
