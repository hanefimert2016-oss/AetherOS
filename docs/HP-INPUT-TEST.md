# HP Build 16 physical result
Installer photo: keyboard + aux ACK, KBD 8, AUX 0, ERR 0. Keyboard packets
arrive. No AUX data bytes had arrived at the moment shown; a moving cursor
cannot be inferred from the photo. User reports touchpad misbehavior.
Wi-Fi PCI class detected, native DMA admission not available.

Next build explicitly resets and negotiates relative PS/2 stream mode,
1:1 scaling, resolution and sample rate, reads the device ID and uses
the corresponding 3- or 4-byte packet format. Unknown modes are rejected,
corrupted/partial packets resynchronize and single-packet movement is
bounded. Installer shows ID and packet counts. Absolute multitouch/I2C
HID is not implemented. Model tests and QEMU are not physical HP tests.

Wi-Fi displays the precise admission reason rather than hiding it behind
a generic message. No DMA or IOMMU checks were bypassed. A normal boot
shows that W is required. Probe failure remains fail-closed.
