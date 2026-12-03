# Build 66: isolated MP3 and firmware hardware groundwork

- MP3 Layer III uses minimp3 (CC0, exact upstream header blob d4f237164ec6f6efbb55e0709f393e15a62bcb8c). Decoder execution is restricted to the existing CPL3 Wuffs worker. Bounded batches, no decoder pointers crossing the IPC boundary, 48 kHz stereo PCM, existing AC97 virtual output. Not gapless; physical HDA output is not implemented.
- CI generates a two-second synthetic MP3 and checks real decoded nonzero PCM.
- CI streams the maximum LFS1 object (4,294,966,784 bytes) over loopback TCP into an unlinked ordinary temporary file, remounts the LFS journal, and checks its entire SHA-256 plus high-offset samples. This exercises the real filesystem implementation but not guest HTTPS, physical SSD or Wi-Fi throughput. It never opens a physical disk.
- UEFI Block I/O inventory records whole media size, sector geometry, device-path class, and read-only/removable flags before ExitBootServices. No disk writes. HDA preboot observation reads PCI configuration and already-enabled D0 controller registers through the firmware protocol. No reset, codec verbs or DMA. Shell diagnostics: ssdinfo, hdainfo, batteryinfo.
- Build65 EFI staging tool remains available for an existing mounted ESP. Native AHCI, NVMe and VMD storage after ExitBootServices and GPT persistence still require development. Battery state remains unavailable without a valid ACPI AML/EC runtime.
- MP4/H.264/AAC and YouTube are not implemented. The existing FVID converter is a local-video workaround, not native MP4 decoding. No Chromium or Linux kernel.
