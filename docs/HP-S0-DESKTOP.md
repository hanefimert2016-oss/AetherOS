# Build 21: HP S0 antenna + clean desktop
Physical Build 20 photo: "S0 antenna needs separate calibration [0C3]=051".
The previous driver rejected eFuse antenna bit 6. 0x51 indicates a
single antenna board with S0 selection. The new original antenna decoder
selects the board switch from eFuse, programs and verifies the PCIe local
descriptor and antenna route, and calibrates the selected route with
independent S0/S1 entry points using the existing BSD-derived algorithm.
Calibration still requires two agreeing complete IQ measurements, saved
register restoration, and successful LC; failures prevent DMA and network
traffic. No eFuse writes or invented TX power values. Bluetooth coexistence
and active VT-d domains remain unsupported. This is experimental: model
tests cannot establish physical RF calibration, reception, association,
DHCP, regulatory compliance or Internet connectivity.

Register-semantics references (no Linux code imported): eFuse C3 bit 6,
single antenna and PCI local descriptor 0x384; board route register 0x948.
https://codebrowser.dev/linux/linux/drivers/staging/rtl8723bs/hal/HalBtc8723b2Ant.c.html
https://linux.googlesource.com/linux/kernel/git/dhowells/linux-fs/+/refs/heads/afs-dns/drivers/net/wireless/realtek/rtlwifi/btcoexist/halbtc8723b1ant.c
Existing BSD calibration attribution remains in rtl8723be_rfcal.c.

Desktop defaults: widgets off on a fresh install; saved user choice wins.
No large ambient header or wing artwork when widgets are disabled.
Live task overview button, running apps on adaptive shelf, active icon
click minimizes, Ctrl+Alt+D minimizes all windows, F3 restores windows.
Existing pinned icons remain accessible and wrap in columns. Maximum
eight built-in windows; no silently evicted window at capacity.
The release boot animation and existing installer safety remain.
