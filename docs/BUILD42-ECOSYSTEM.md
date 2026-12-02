# Build42 integrated ecosystem milestone

All changes share the existing Build41 branch. Release identity 2.0.42-beta is selected only for this CI build. This is not the entirety of the Build41 audit roadmap.

- MiniWeb/5: 384 nodes, 256 CSS rules, compound selectors and specificity, up to eight same-origin authenticated external CSS/classic-JS resources of at most 8 KiB each. No external JS engine, modules, cross-origin fetch, full CSS or process isolation.
- Native Marketplace on Wi-Fi/Ethernet: disallow unauthenticated COM1 replies in native builds, require current catalog for downloads, clear stale remote metadata, validate manifest name/version/digest. Shared app install/remove requires primary account; Run once stays restricted and available without elevation. Unverified local overwrite is refused. No arbitrary native execution or per-app admin grants.
- Direct FAPP browser downloads: no silent overwrite, flush supported PFS, accurate RAM/disk status.
- Host publishing helper: validated FAPP source PR with byte-identical rebuild; reviewed main CI publishes catalog and release. No guest token, no direct physical publishing yet. No PR/release actually submitted by this change.
- Native Updater for both transports: strict FOSUP/1 validation and channel/version checks. Owner can download a newer exact-length ISO through HTTPS to authorized FalconFS Downloads, verify manifest digest before committing; no GPT/ESP/boot partition write. This is staging, not installation/rollback or independent signature verification.
- CI: existing hardware/model tests plus external resource and manifest tests, and actual GUI native HTTPS catalog/install/launch gate using public GitHub. No physical-device validation.
- Still missing: independent processes, full JS/CSS, Windows API compatibility, general filesystem, safe transactional boot updates, independent publisher signatures, modern physical audio/Ethernet/input/NVMe drivers, unrestricted large downloads. Never mark these complete.
