# Build70: repair Build69 and exercise actual MP4/AVC decode

Host and freestanding codec builds now select USE_DEFAULT_STDLIB explicitly, so the upstream embedded AAC port does not try to include unavailable hlxclib/stdlib.h. Existing upstream version hashes and licenses remain intact.

The maximum allowed kernel reservation is 80 MiB (previously 64 MiB); actual memory allocation still equals the ELF load span, and all three bases 32, 128 and 256 MiB remain below the isolated user-mode arenas. New CI test generates Baseline MP4 and decodes each of eight actual container samples. Build69's codec tests and all previous device and site regressions remain enabled.

No claim of YouTube playback or real physical hardware support. The Helix license review is still required before distribution.
