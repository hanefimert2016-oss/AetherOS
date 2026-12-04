# Build 112 phone pairing

CodeDium F10 opens review mode. Press F4 to export the selected app and display a QR. Scan using the phone camera, check the application identifier, pass the existing Turnstile challenge and approve. Return to the device and press Enter. There is no manual credential transfer. Press Escape to cancel or F4 for a fresh QR. Older manual tokens remain supported.

The device generates a 128-bit private verifier using the existing hardware-entropy gate. The QR contains its SHA-256 hash, exact package digest and app identifier only. The relay validates the phone challenge, writes a short-lived authorization, and atomically consumes it only for a matching private verifier and package. Existing review validation, quotas and maintainer approval are retained. Device confirmation remains explicit. No production bypass is added.

QR encoder: Project Nayuki, MIT license, pinned source revision 9a217d443937f60cc56c1458c39a211d7f2d3af5, adapted to freestanding FalconOS. License retained in both source files.

Build 112 also repairs a missing brace in the Build 111 Wi-Fi host test. Full RF/UEFI/browser tests are skipped in this requested fast ISO workflow; compile and package checks remain. Production deployment uses the existing guarded Cloudflare environment and requires its configured variables, secrets and approval. No live success is inferred from source changes.
