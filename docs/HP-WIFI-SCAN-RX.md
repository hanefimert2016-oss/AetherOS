# Build 22 - RTL8723BE passive scan RX investigation
HP physical Build 21 reported a scanning message but empty AP list. This
establishes the user reached scan UI, not an RF reception proof.
Separate the power-on/IQK switch encoding (S0=0, S1=0x280) from the
operational internal Wi-Fi switch (S0=0x280, S1=0). Select the board route
after IQK, notify firmware of its internal switch, read back the route.
Explicitly set unassociated MAC mode, management/data RX acceptance,
FCS/PHY metadata, disabled BSSID checks, and verify RX ring base, MAC RX
and DMA pause registers. PCIe control upper byte enabled before DMA.
RX packet counters distinguish completed descriptors, accepted packets,
CRC/ICV failures and firmware reports. UI shows per-scan RX/OK/DROP/CRC,
beacons, parse/other-channel rejections, hidden networks, FIFO and
antenna route. 650 ms passive channel dwell, second 900 ms sweep only
if no visible AP was learned. No active probes or new TX channel masks.
Only channels 1-11, 2.4 GHz, WPA2-Personal AES supported; test a visible
2.4 GHz hotspot on channel 1, 6 or 11. Tests use synthetic registers and
frames; real RF and DHCP still require the HP. No IOMMU or DMA admission
checks bypassed, no eFuse writes, no Linux driver source imported.

Hardware facts consulted: RTL8723BE receive control, PCIe register map,
one-antenna internal switch and firmware antenna descriptor:
https://codebrowser.dev/linux/linux/drivers/net/wireless/realtek/rtlwifi/rtl8723be/reg.h.html
https://codebrowser.dev/linux/linux/drivers/net/wireless/realtek/rtlwifi/rtl8723be/hw.c.html
https://git.zx2c4.com/linux-rng/tree/drivers/net/wireless/realtek/rtlwifi/btcoexist/halbtc8723b1ant.c?id=8d65b08debc7e62b2c6032d7fe7389d895b92cbc
