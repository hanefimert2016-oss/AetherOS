# Wi-Fi connection and packet pipeline
The station controller orchestrates passive channel scanning, actual beacon
parsing, WPA2 PSK credential derivation, association, EAPOL and encrypted
Ethernet traffic. It refuses unsupported security, requires an external
cryptographic RNG, closes its port until M4 submission, bounds RX work and
expires failed associations or lost beacons. The DMA data path copies MPDUs
into mapped ring buffers, publishes descriptor ownership, kicks the selected
queue, extracts CRC-checked RX payloads and rearms descriptors.
The native IPv4, DHCP, DNS, ARP and TCP path now accepts an explicitly bound
authenticated Wi-Fi station instead of hardcoding RTL8139 in DHCP and IPv4.
Wi-Fi starts with no assigned IP; QEMU RTL8139 retains its static defaults.
Link loss clears native routes. No production radio provider is registered.
Tests drive production station and ring functions with models.

This is not yet a usable physical RTL8723BE driver. The missing production
provider must supply board-specific MAC/BB/eFuse initialization, persistent
native DMA mapping and engine control, RF calibration selection, regulatory
TX power, RNG and hardware RX/TX completion. Do not register a fake provider.
WPA3/PMF, group rekey, roaming, HT and power saving remain unsupported.
The offline wizard remains the supported setup path. A physical test is
still required even after the backend is implemented.
