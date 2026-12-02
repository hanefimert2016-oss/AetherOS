# Build 24 - repeated scan and error recovery
The user reports some result on the first scan and none on the second.
The photo shows "Association / radio failed; scan again or skip". It
does not prove a completed association or show the first SSID list.
Existing installer logic overwrote every station error with the same
text. Existing F5 reused a live card even if the packet transport had
failed, and tune ignored a failed RX drain. The new implementation
separates scan/tune/RX/TX/auth/handshake errors and retains failure stage
and channel. F5 restores the unassociated BSSID and RX policy without
rewinding a running RX ring. TX queues share one 250ms drain deadline
and stay paused during passive scans. No active probes.
For a failed hardware transport, user-triggered restart requires RX
idle, confirmed PCI bus master disable and no pending PCIe transactions.
Each cold initialization uses a fresh permanently reserved DMA bank.
At most three banks per boot; any unverified stop requires reboot.
No IOMMU bypass or reused live DMA memory. No eFuse/disk writes.
Model tests cover repeated scan after tune failure, RX failure, and TX
submission failure, plus successful real SSID parsing from test frames.
Physical HP retry, reception, WPA2 and DHCP still unverified.
Reference hardware facts: RXDMA idle bit 1, pause bit 2, PCIe Device
Status Transactions Pending bit 5. See RTL8723B register definitions.
