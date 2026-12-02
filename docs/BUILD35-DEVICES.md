# Build35 device diagnostics

QEMU TCG-only Intel 82574L e1000e (8086:10d3) and ICH AC97 (8086:2415) drivers. Actual I/O BAR accesses and bounded identity DMA. No physical or passthrough admission for these new drivers, no HDA support. Audio Center/F5 or terminal pcmtest plays PCM. Installer F7 DHCP and gateway ping, F8 PCM test. CI must observe real DHCP/ping, DMA completion, and non-silent WAV. This is not a test of physical HP hardware.
