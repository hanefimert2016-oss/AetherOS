#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d);trap 'rm -rf "$tmp"' EXIT
flags=(-std=c11 -Wall -Wextra -Werror -ffreestanding -fno-builtin -nostdinc -mno-red-zone -O2)
for module in wifi_scan wpa2_psk wifi_aes wifi_ccmp wifi_handshake wifi_link rtl8723be_pci;do
    cc "${flags[@]}" -c "drivers/$module.c" -o "$tmp/$module.o"
done
ld -r "$tmp"/*.o -o "$tmp/falcon_wifi_combined.o"
test -z "$(nm -u "$tmp/falcon_wifi_combined.o")"
cc -std=c11 -Wall -Wextra -Werror -Idrivers tests/wifi_protocol_smoke.c drivers/{wifi_scan,wpa2_psk,wifi_aes,wifi_ccmp,wifi_handshake,wifi_link,rtl8723be_pci}.c -o "$tmp/smoke"
"$tmp/smoke"

python3 tools/embed_rtl8723be_fw.py firmware/rtl8723befw_36.bin "$tmp/rtl8723be_firmware.inc"
cc "${flags[@]}" -I"$tmp" -c drivers/rtl8723be_firmware.c -o "$tmp/fw.o"
cc "${flags[@]}" -c drivers/rtl8723be_transport.c -o "$tmp/transport.o"
ld -r "$tmp/fw.o" "$tmp/transport.o" -o "$tmp/hardware.o"
test -z "$(nm -u "$tmp/hardware.o")"
cc -std=c11 -Wall -Wextra -Werror -Idrivers tests/rtl8723be_transport_test.c "$tmp/hardware.o" -o "$tmp/transport-test"
"$tmp/transport-test"

cc "${flags[@]}" -c drivers/rtl8723be_platform.c -o "$tmp/platform.o"
cc -std=c11 -Wall -Wextra -Werror -Idrivers tests/rtl8723be_platform_test.c "$tmp/platform.o" "$tmp/hardware.o" -o "$tmp/platform-test"
"$tmp/platform-test"

cc "${flags[@]}" -c drivers/rtl8723be_rfcal.c -o "$tmp/rfcal.o"
cc -std=c11 -Wall -Wextra -Werror -Idrivers tests/rtl8723be_rfcal_test.c "$tmp/rfcal.o" -o "$tmp/rfcal-test"
"$tmp/rfcal-test"

cc "${flags[@]}" -c drivers/wifi_station.c -o "$tmp/station.o"
cc "${flags[@]}" -c drivers/rtl8723be_packet.c -o "$tmp/packet.o"
cc -std=c11 -Wall -Wextra -Werror -Idrivers tests/wifi_station_test.c "$tmp/station.o" "$tmp/falcon_wifi_combined.o" -o "$tmp/station-test"
"$tmp/station-test"
cc -std=c11 -Wall -Wextra -Werror -Idrivers tests/rtl8723be_packet_test.c "$tmp/packet.o" "$tmp/platform.o" "$tmp/hardware.o" -o "$tmp/packet-test"
"$tmp/packet-test"
