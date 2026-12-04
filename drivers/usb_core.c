/* FalconOS USB controller inventory using actual PCI class information.
 * No speculative port/MMIO probing, resets, DMA or fabricated endpoints.
 * UHCI/OHCI/EHCI/xHCI enumeration and transfers need controller drivers. */
#include "falcon.h"
#include "pci_match.h"
static u32 usb_controllers(void){
 u32 count=0;
 for(u32 i=0;i<pci_inventory_count();i++)if(fpci_usb_controller(pci_inventory_field(i,1)))count++;
 return count;
}
void usb_init(void){/* Discovery uses the shared PCI inventory, refreshed at boot. */}
bool usb_present(void){return usb_controllers()!=0;}
i32 usb_device_count(void){return 0;/* No native endpoint enumeration yet. */}
bool usb_keyboard_connected(void){return false;/* Firmware boot input is separate. */}
bool usb_storage_connected(void){return false;}
const char *usb_summary(void){
 static char buf[64];char n[16];u32 count=usb_controllers();
 if(!count)return "USB: no PCI controller detected";
 k_strcpy(buf,"USB: ");k_itoa(count,n,10);k_strcat(buf,n);
 k_strcat(buf," controller(s), native transfers unbound");
 return buf;
}
