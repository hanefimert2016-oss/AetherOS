# Build 62 validation

Candidate based on Build 61. Preserve the verified DMA stop gates; never force unsafe ownership or reuse a published DMA arena. The new network tests cover retaining scan results after an authentication/association timeout and protecting an active Wi-Fi link from manual scans. The Falco changes align width measurement and drawing and poll Wi-Fi during parsing.

Acceptance: successful host regressions, genuine UEFI ISO build, QEMU boot and live-site visual smoke tests. Physical RTL8723BE authentication, DMA recovery, and traffic durability require a separate physical test; a QEMU success does not establish those outcomes.
