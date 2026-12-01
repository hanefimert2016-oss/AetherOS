# Physical PCI resources and DMA mapping evidence
FalconBoot now queries UEFI PCI I/O for 10ec:b723, actual BAR2 resource
descriptors, power state and, when D0 with memory decoding enabled,
SYS_CFG/MCUFWDL and whether the MAC looks initialized.
When not bus mastering and in D0, the probe allocates a 4 KiB PCI I/O
common buffer, maps it, records the returned bus address, unmaps and
frees it before ExitBootServices. No device is given the address.
No PCI config writes, MMIO register writes, RF transmission or disk writes.
Use Terminal `wifiinfo` to read the versioned boot record.
The released mapping is not a live native DMA mapping. Native IOMMU,
board-specific initialization and radio/data-path binding are still open.
Reference: https://uefi.org/specs/UEFI/2.10/14_Protocols_PCI_Bus_Support.html
