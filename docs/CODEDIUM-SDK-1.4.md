# FalconOS Build104: CodeDium SDK 1.4, PFS2 and Ethernet repair

Base: Build103 ee8ea75b1218146577b61bbc871317bfd43b0725. Its native PNG, FVID and CodeDium live dashboard acceptance passed. Its live GitHub and tab cache acceptance timed out, so it is not a fully verified ISO.

## Package limit
FAPP/1 maximum is 8191 bytes; the SHFS data slot is 8192 bytes plus NUL. Source editor, packager, host bridge, native HTTP review and Worker validation are updated together. PFS2 uses separate partition-relative sectors 8448..13055, 128 slots, two 18-sector banks per slot. It reads old PFS1 records if no valid PFS2 record exists. The validated 0xFA partition must be large enough. Older/smaller partitions keep PFS1 and cannot persist large files. No repartitioning or destructive migration. Old OS versions will not see new PFS2 changes; back up before downgrade. The existing 4 KiB workspace record is retained as a compatibility fallback. Larger installed files are persisted through PFS2.

## Text and canvas
`#ui:input=Name|name` declares an app-local ASCII text field (4 fields, 64 chars each). Click or select using Up/Down and press F4; Enter/Esc ends editing. `textshow name` prints text as inert data, `textclear name` clears it, `textlen length name` copies length into an integer variable. No shell expansion or text execution. `#ui:canvas=Diagram` adds a canvas widget; up to 16 shapes with `#ui:draw=rect|10|10|80|40|teal` or `#ui:draw=line|0|0|100|100|blue`. Coordinates are 0..100 normalized; rectangles must remain inside bounds. This is declarative drawing, not a general graphics API.

## Visual designer
F12 toggles palette and layout view. Click a component or press 1..5 to add a starter declaration. Drag existing widget rows to exchange their order; Ctrl+Up/Down also reorders. Source metadata, script commands and draw declarations remain in place. F9 runs ordinary validated native preview; Ctrl+Z restores the last edit. This is a bounded component designer, not a free-positioning IDE.

## Ethernet
QEMU legacy e1000 I/O BAR reads return zero and writes are ignored. The three 8254x models now use validated aligned BAR0 MMIO in the existing supervisor identity map; the 82574L indirect I/O path remains. TCG-only admission, descriptor DMA restrictions and real ARP/IPv4/ICMP tests are unchanged. Physical device support is not claimed.

## Verification and deploy
Host regression tests cover the source interpreter, UI grammar, designer reorder, 8191-byte packages, old PFS1 replay and PFS2 COW fallback, plus Python and relay policy. Native QEMU retains strict visual/media/browser requirements. The GitHub live test has a bounded 480s external-site window (previously 300s), not a relaxed acceptance assertion. New network results and screenshots are pending CI.

Cloudflare production deploy requires existing account credentials, D1 ID and public Turnstile site key. Use the dedicated manual deployment workflow after verification; credentials must stay in protected environment secrets. Do not auto-publish apps or alter reviewed releases.
