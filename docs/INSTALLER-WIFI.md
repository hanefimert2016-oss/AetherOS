# Optional experimental native Wi-Fi
The wizard scans real received beacons only if the operator explicitly selects
Scan/F5 and the RTL8723BE hardware admission succeeds. It presents a three-row
scrolling list, arrow key and mouse selection, masked ASCII WPA2-Personal
password entry and association. Passwords are immediately erased and never
stored. A DHCP lease is shown only on success, and is not reported as proof
of Internet access. Escape or the offline button is always available.
Without a supported physical device the normal Enter path still skips.
Wi-Fi failure is not a disk installation requirement.

The new native backend is restricted to a validated uncached BAR and direct
DMA32 without ACPI-described remapping, S1 antenna and an enabled radio switch.
It is experimental and physical RTL8723BE has not been tested. See
RTL8723BE-NATIVE.md. QEMU verifies fallback, not physical radio.
