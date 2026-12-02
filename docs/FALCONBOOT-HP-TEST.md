# Physical HP Build 12 kernel load failure
The physical display reported ERROR KERNEL LOAD, before Wi-Fi preparation.
The previous loader depended on a firmware filesystem protocol and a fixed
64 MiB allocation at physical 32 MiB. Neither failure was distinguishable.

This revision embeds three independently linked native kernel payloads in
BOOTX64.EFI. No runtime USB filesystem read is needed. The firmware allocates
the actual linker-reported image and BSS span, trying 32, 128 and 256 MiB.
Each payload is verified with its own CRC32; DMA bounds use actual linker
symbols. Failures identify image protocol, image address, allocation or CRC.
The original standalone kernel file is retained in the ISO for inspection.
This is not general dynamic relocation; the three bases are fixed options.
Physical HP boot is still unverified. The default boot keeps firmware Wi-Fi
probing disabled; use RAM-only and do not install to internal disks.
