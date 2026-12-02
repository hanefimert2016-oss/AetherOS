# Build 64 candidate — desktop, Discover, power diagnostics

Based on Build 63's bounded browser upgrades and Wi-Fi recovery. Eight procedural wallpapers, desktop context-menu cycling, persisted selection on a validated FalconFS partition. Bulk clipped framebuffer fills, row-based wallpaper color lookup and removal of redundant full-screen blur. No measured FPS claims yet.

Discover reuses a verified catalog, avoids TLS requests when offline, and opens the Codedium editor for the explicit public-review flow (F10). The user's explicit authentication and confirmation remain required. No unattended publishing.

QEMU-only AC97 test progresses via polling instead of freezing the desktop. The synchronous diagnostic wrapper remains for CI; real HDA codec support is not implemented.

Checksum-validated firmware ACPI tables are read within memory-map ranges, and a bounded AML identifier scan reports battery and EC hints. This does not establish battery presence, charge percentage or AC state. No AML execution, guessed EC register access or power-control writes are added.

CI adds wallpaper persistence and malformed power-tag/AML hint tests. Physical HP audio, battery telemetry, broader media/JavaScript APIs and YouTube playback remain open.
