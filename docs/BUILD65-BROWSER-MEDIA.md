# Build 65 candidate

Based on Build 64. New read-only browser document and CSS budget 4 MiB, aggregate 16 MiB, restricted JS source 256 KiB, four lightweight tabs (one DOM, reload on switch), direct HTTPS Wikipedia search and consolidated toolbar. Existing HTTPS/package checks remain mandatory. No claims of Chromium, full JS/Web APIs or YouTube playback.

The LFS1 and Content-Length cap is now 4 GiB minus 512 bytes; complete downloads remain authenticated, bounded, journaled and SHA-256 verified. This is not a tested full-size physical transfer. Storage requires a validated dedicated ATA FalconFS data partition.

Native FVID1 is a 24-byte little-endian header followed by exact RGB565 frames, up to 320x180 and 24 fps. Open from Files; F8 enables a video wallpaper in the current unlocked session. Convert local video with tools/falco_media_convert.py. WAV parsing accepts exact RIFF PCM 48 kHz mono/stereo 16-bit; file playback is chunked through the existing QEMU-only AC97 diagnostic hardware, not a physical HDA driver or a gapless media pipeline. MP4/MP3/AAC/Opus codecs and arbitrary modern web video remain unsupported.

Updater displays true ISO download progress and preserves manifest hash verification; no automatic boot partition update. tools/stage_ssd_efi.py can stage a verified EFI binary on a pre-mounted FAT ESP, without partition/bootloader/NVRAM changes. This does not install a native SSD filesystem. Physical NVMe/AHCI/VMD I/O, GPT data partition support, real battery state and HDA remain open; never format a user's disk to test this build.
