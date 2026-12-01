# RTL8723BE experimental development
The PCI inventory recognizes 10ec:b723. The original FalconOS protocol modules
implement bounded beacon/RSN parsing, WPA2 PSK PMK/PTK/MIC, AES/CCM, CCMP,
four-way handshake and Ethernet/802.11 encapsulation. No Linux driver code.
No RTL8723BE hardware backend exists yet: no firmware load, RF/BB calibration,
DMA, real scan, physical association or DHCP. The kernel reports the device
as detected / driver incomplete, never active. No production or hardware
acceptance claim. Protocol tests use synthetic frames, not a radio.
References: IEEE 802.11, RFC 1042, RFC 2104, RFC 3394, RFC 3610,
RFC 8018, FIPS 180-4, FIPS 197, PCI Local Bus Specification.
Realtek product page: https://www.realtek.com/Product/Index?id=609
