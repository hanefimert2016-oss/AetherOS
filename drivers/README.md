# FalconOS native drivers

This directory contains the FalconOS hardware layer. It builds as
freestanding C against FalconOS's own kernel API, with register values
defined by hardware specifications, not imported kernel headers.

- `falcon_hw.h`: native ATA register definitions.
- `falcon_drivers.c`: native startup and device status.
- `ata_pio.c`: legacy ATA PIO storage.
- `rtl8139.c`: RTL8139 Ethernet path.
- `virtio_net.c`: network configuration and virtio discovery.
- `usb_core.c`: OHCI/EHCI controller discovery and experimental enumeration.
- `pci_extended.c`: PCI inventory, read-only capability discovery.
- `hid_keymap.c`: native AT Set-1 scan-code inventory.
- `nvme_identify_test.c` and `xhci_command_test.c`: test-only controller diagnostics.

The previous directory's documentation described the existing implementations
as clean-room FalconOS code based on public hardware specifications and
stated that Linux kernel source had not been copied. We retain those
implementations, remove the old UAPI shim and foreign-ABI key identifiers,
and use native initialization names. No Linux kernel driver source,
headers or loadable modules are added by this refactor. This does not
establish independently verified historical provenance for every line.

New drivers must be implemented against hardware specifications, with
reviewed provenance and tests. This layout does not provide new Wi-Fi,
I2C/SPI touchpad, general NVMe I/O or universal USB support.
