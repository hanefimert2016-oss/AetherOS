# Build 68: HDA and firmware telemetry

Based on Build67. The experimental HDA path discovers analog codec widgets, selects a supported DAC-to-pin route, sets 48 kHz stereo PCM, and polls a two-entry DMA descriptor list. A real machine must have a unique firmware BAR, a retained exact identity-mapped common buffer, verified UC mapping and inactive VT-d translation. It is invoked only by an audio test or local playback. The driver fails closed on unsupported routes, ambiguous hardware, unsafe ownership or failed DMA stop. No vendor-specific Realtek coefficients, HDMI, DSP/SOF or physical validation are claimed.

The separate QEMU HDA test records real audio to a WAV backend; nonzero samples and DMA completion are required. Existing AC97 regression remains.

Firmware battery charging protocol (when implemented) provides actual boot-time charge percentage. This is explicitly a snapshot, not live AML/EC telemetry. Unsupported devices display unknown. No charging control calls.

VMD IDs and firmware PCI segment/BDF for NVMe endpoints are recorded. Boot Services read whole-disk sector zero and GPT header CRC through firmware Block I/O; no partition writes. This is not a post-ExitBootServices VMD/NVMe/AHCI driver or installation permission.

Commands: hdainfo, batteryinfo, vmdinfo, ssdinfo. The original Wi-Fi and browser remain unchanged. H264/AAC and YouTube remain separate codec/browser work.
