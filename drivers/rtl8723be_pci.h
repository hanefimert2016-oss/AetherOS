#ifndef FALCON_RTL8723BE_PCI_H
#define FALCON_RTL8723BE_PCI_H
#include "falcon_wire_types.h"
/* Standard PCI configuration only; does not activate RF or DMA. */
typedef falcon_u32 (*falcon_pci_read32)(falcon_u32,falcon_u32,falcon_u32,falcon_u32);
struct falcon_rtl8723be_pci {
 falcon_u32 bdf, subsystem, command, revision;
 falcon_u64 memory_bar;
 falcon_u32 io_bar;
 falcon_u8 bar_index, pcie_cap, pm_cap, power_state, msi_cap, msix_cap, malformed_caps;
};
int falcon_rtl8723be_probe(falcon_pci_read32 read,falcon_u32 bus,falcon_u32 dev,falcon_u32 fn,struct falcon_rtl8723be_pci *out);
#endif
