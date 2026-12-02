# Core priorities after Build46

## Real Wi-Fi
- Never release or reuse a DMA arena after a failed stop.
- On an explicit F5 retry, re-observe PCI command bus master disable, controller idle and PCIe pending-clear. Failure is still a hard refusal.
- Keep repeated Scan requests idempotent during an active scan. Test consecutive scans and repeated scan input in the network model.
- Physical RTL8723BE acceptance: cold boot, two scans, join WPA2, disconnect, join another AP, unplug/reconnect, DHCP, HTTPS. Record any DMA stop check that fails.

## Falco
- MiniWeb/7 evaluates supported width media queries in screen/linked CSS at load using the window viewport; reload after resize.
- Full modern HTML/CSS/ECMAScript, JPEG/PNG/WebP, forms, fonts, canvas, process isolation and asynchronous network remain separate work. Do not call this Chromium-compatible.
- A production browser needs isolated user processes, memory mapping, reliable heap, timers, a TLS/network IPC interface, image decoders, and a tested web engine. No Linux kernel code reuse.

## Publish and Update
- Native Publish still requires an authenticated service or a device authorization flow plus native authenticated HTTPS API requests. Never put a GitHub repository secret in an ISO or guest source. Maintain explicit review and SHA-256 verification.
- For a tested Beta artifact, use the Marketplace workflow build-os-update.yml on branch updates, with its exact successful run ID and exact kernel semantic version. The workflow verifies artifact provenance, kernel version, ISO and checksum before publishing an immutable release and advancing only that channel.
- Stable and Alpha must be separate tested release builds; do not relabel a Beta ISO.
- Native Update currently downloads a verified ISO to authorized FalconFS; automatic boot partition replacement is not implemented.

## Desktop
- Actual Desktop files and folders, explicit package installation, stable app IDs and persisted shortcuts.
- Folder double-click opens its real children; Backspace/Left goes to the parent.
- Test on physical hardware with a safe persistent disk; RAM-only exports cannot survive reboot.
