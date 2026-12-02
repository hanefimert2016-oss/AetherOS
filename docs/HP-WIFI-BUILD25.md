# Build25 - physical HP report follow-up

Build24 photo: AP 9, RX 142, good 129, drop 13, CRC 0, channel 3, auth response timeout, HISR 0x100043. Bit 6 is management DMA completion, bit 1 is RX descriptor unavailable, bit 0 is RX completion. Not proof of over-air ACK. Second scan reportedly says DMA stopped; exact wording unavailable.

64 RX descriptors (16 TX per queue unchanged), idle RX servicing and selective RDU W1C, bounded TX DMA completion and three authentication attempts, queued response before timeout, phase-specific deadlines. Request RX idle before host DMA pause. F5 bounded cold recovery with original safety gates; no unsafe reuse, IOMMU bypass, disk or eFuse writes. Diagnostics: TX/DONE/RDU/AUTH RX. New host regressions for quiet drain, bounded auth retries and RX ring wrap. Actual HP WPA2/DHCP remains unverified. Hardware facts checked against Linux RTL8723BE register definitions and RTL8723B RXDMA_CONTROL definitions; no Linux code copied.
