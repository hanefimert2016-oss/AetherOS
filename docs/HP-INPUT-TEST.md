# HP physical input report, Build 14
The user reached FalconOS in both normal and firmware Wi-Fi probe mode.
Neither the built-in keyboard nor touchpad worked after boot. Wi-Fi
association is not established by this report.

Build 15 explicitly initializes both i8042 ports, selects keyboard Set 2
with controller translation to existing Set 1, enables auxiliary streaming,
uses one status-bit demultiplexer for keyboard/mouse IRQs and periodic PIT
polling, and rejects timeout/parity data. Initialization is bounded.
Installer displays live PS/2 ACK status and keyboard/aux byte counters.

The touchpad is supported in relative PS/2 compatibility mode only. USB
HID and I2C-HID are not implemented by this change; if the counters do not
move on HP, collect actual ACPI/Windows hardware IDs before choosing the
appropriate native bus driver. Do not install to a physical disk.
