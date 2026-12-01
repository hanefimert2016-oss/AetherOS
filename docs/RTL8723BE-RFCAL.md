# New BSD-based calibration route (2026-12-01)

FreeBSD introduced RTL8723BU support on 2026-09-01:
https://github.com/freebsd/freebsd-src/commit/551b7c5e12bfea623a47edf97ad5689732a1233f
The 8723BU uses the same RTL8723B family but USB transport; the PCIe
RTL8723BE is not listed as supported by FreeBSD rtwn_pci or OpenBSD rtwn.
The BSD-2-Clause licensed common calibration implementation provides a
legitimate alternative to importing Linux driver source. FalconOS adapts the
S1 LC/IQK sequence into explicit callback-driven C, requires board readiness,
blocks continuous TX, checks full raw failure flags, rejects inconsistent
measurements, restores temporary registers and calculates the correction
matrix only after two agreeing complete runs. License ships in the ISO.

This is a prototype for **S1 only**, not a complete physical driver. It needs
actual serialized BB/RF/firmware I/O, board-specific eFuse/antenna and RF init,
thermal/power tables, DMA address mapping, IRQ/polling and data-path binding.
Do not assume an HP board uses S1. The callback is intentionally not wired
to real hardware at boot. Passing register-model tests does not prove radio
calibration or Internet access. No Linux source is included.

Other research:
https://man.freebsd.org/cgi/man.cgi?query=rtwn_pci&sektion=4
https://man.openbsd.org/rtwn.4
https://github.com/n-e-o-w-u-l-f/rtwn8723be-netbsd/blob/main/STATUS.md
The NetBSD port is also experimental and hardware acceptance remains open.
