# RTL8723BE experimental development
The PCI inventory recognizes 10ec:b723. FalconOS protocol modules implement
bounded beacon/RSN parsing, WPA2 PSK PMK/PTK/MIC, AES/CCM, CCMP,
four-way handshake and Ethernet/802.11 encapsulation.
The unchanged vendor firmware and experimental hardware transport primitives
are now included; see RTL8723BE-TRANSPORT.md. Actual board power initialization,
RF/BB calibration, validated MMIO/DMA mapping, IRQ, scan, packet I/O and IP
integration remain incomplete. The card must not be reported active.
Tests of synthetic frames/registers are not physical Wi-Fi tests.
