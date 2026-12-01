# Optional Wi-Fi setup
After keyboard selection, the first-boot wizard displays a Wi-Fi page using
the actual PCI inventory. RTL8723BE is detected but not yet a working radio.
Scan is visibly unavailable: no synthetic SSIDs, no password collection and
no false success. Continue without Wi-Fi (mouse or Enter) proceeds to disk
selection with the previous RAM-only safety default. No disk is formatted.
CI tests the actual installer in QEMU with no physical Wi-Fi device and
captures screenshots of the Wi-Fi screen and the subsequent disk screen.
This is an offline setup path, not operational wireless networking.
