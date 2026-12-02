# FalconBoot native UEFI
FalconBoot is the sole kernel entry. The legacy Multiboot stub is removed.
Our versioned private boot ABI carries framebuffer, memory and Wi-Fi records.
The loader checks kernel CRC32 and the kernel validates the handoff. All kernel
sections including BSS must fit within the reserved 64 MiB.
CRC32 is not Secure Boot authentication. x86_64 UEFI only; physical hardware
and USB boot remain unverified.

Build: make iso ENABLE_BOOT_GLB=1 ENABLE_BEARSSL=0
Test: make run-cdrom
The CI extracts the actual ISO ESP, compares the kernel and EFI files, rejects
legacy Multiboot sections, tests malformed native boot records, and verifies the
native handoff and optional Wi-Fi installer offline path in QEMU OVMF.
