# PCI power management and DMA mapping contract
The platform module implements standard PCI PMCSR transition to D0 with the
required recovery delay, validates the device identity and refuses a live
bus master. The DMA pool uses an explicit coherent DMA32 allocator interface
rather than treating a CPU pointer as a bus address. It builds seven TX rings,
one RX ring and separate packet areas, rejecting range/alignment/alias issues
and unwinding failed allocation. Tests model configuration space and allocation.
No physical allocator/mapper (including IOMMU), BAR cache attributes,
chip-specific clock/reset sequence or RF calibration is supplied yet.
The board is NOT activated by this module. No scan, DHCP or physical Internet
acceptance is claimed. The hardware backend must supply those missing parts.
PCI PM reference: https://lekensteyn.nl/files/docs/PCI_Power_Management_12.pdf
