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
