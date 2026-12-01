# Native RTL8723BE hardware backend (experimental)
The kernel now owns a real PCIe backend, not a fake radio provider. It checks
the boot-time BAR resource and identity DMA evidence, validates the ACPI
table set for no DMAR/IVRS/IORT, maps the MMIO window uncached, reserves DMA
buffers inside the FalconBoot-owned kernel memory, and admits only a
single 10ec:b723. It reads (never programs) the on-card eFuse, gates on
programmed board values and the S1 antenna, powers MAC, initializes LLT,
downloads vendor firmware, applies BSD-licensed common PHY tables, performs
LC/IQK over MMIO, programs actual DMA rings and enables PCI bus mastering
only after initialization. Radio callbacks provide physical descriptor I/O,
channel changes and RDRAND. All failure paths disable the device and retain
its DMA arena. There is no automatic activation at boot.

Limitations: the common PHY table is from FreeBSD RTL8723BU and is not
PCIe hardware-proven. This is an experimental S1-only 2.4 GHz, channels
1-11, legacy WPA2 implementation, without IOMMU, antenna diversity,
Bluetooth coexistence, power-save, roaming or WPA3. The platform admission
is conservative and can refuse otherwise valid machines. Actual HP
hardware acceptance, RF measurements and regulatory compliance remain
unverified. No production-ready Wi-Fi or universal RTL8723BE support claim.

BSD reference: https://github.com/freebsd/freebsd-src/blob/551b7c5e12bfea623a47edf97ad5689732a1233f/sys/dev/rtwn/rtl8723b/r23b_priv.h
Register facts: RTL8723BE publicly available register definitions and PCIe
descriptor documentation; UEFI 2.10 PCI I/O; ACPI XSDT format.
No Linux driver source linked or copied.
