# Build 23 - physical Build 22 RX zero
HP photo: channel 11, pass 2, AP=0, BEACON=0, RX=0, OK=0, DROP=0,
CRC=0, FIFO=0, ANT=0x280, DESC=0, CR=0xff, DMA=2. Phone hotspot also
not detected. No completed receive descriptors; SSID parsing is downstream.
This change implements original bounded cold PCIe DMA hang recovery:
DBI status, PCIe function enable and reset only before bus mastering,
with DMA paused and no descriptor ownership by hardware. It explicitly
enables PCIe function, checks all low ring bases, and disables endpoint
ASPM/clock power management during driver ownership, restoring on stop.
No undocumented high-half MMIO writes. It restores normal shared RF
packet traffic arbitration (PTA), firmware grant and antenna ownership
after IQK, rather than changing regulatory masks or forcing continuous TX.
Diagnostics expose OWN, current descriptor, PCIe function, DBI hang bits,
recovery flag, grant, WLAN activity, BB and IRQ status. The RF/PCIe actual
cause remains unproven until hardware tests. No disk/eFuse writes.
Register facts consulted, no Linux source imported:
https://codebrowser.dev/linux/linux/drivers/net/wireless/realtek/rtlwifi/rtl8723be/hw.c.html
https://codebrowser.dev/linux/linux/drivers/net/wireless/realtek/rtlwifi/rtl8723be/reg.h.html
https://codebrowser.dev/linux/linux/drivers/net/wireless/realtek/rtlwifi/btcoexist/halbtc8723b1ant.c.html
