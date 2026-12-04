# FalconOS Build 102 — native media, input and SDK 1.2

## Photos and media
Open local PNG/JPEG/WebP files from Files or Falco Downloads, or type `view <file>` in Terminal. Photos is the image mode of the existing Video/Falcon Media application. It uses the existing isolated decoder and separate image buffer; compressed input <=128 KiB, dimensions <=512x512. Zoom modes: fit, 100%, 200%. Transparency is shown on a checkerboard. The file open path supports SHFS binary files, RAM downloads, JFS and LFS within the existing store limits.

Video and audio retain the existing supported codecs (FVID RGB565, bounded MP4/fMP4 AVC Baseline or MJPEG, AAC-LC, MP3 and PCM WAV). Added mouse controls, timeline, pause/restart, bounded seek and optional repeat for silent video. Fragmented synchronized audio/video seek and general adaptive streaming are still unsupported; stop/pause may allow an already submitted PCM chunk to finish. YouTube playback is not claimed. The strict QEMU gate seeds actual small PNG and FVID files, opens through the ordinary guest terminal and validates the colors in real framebuffers and advancing video frame IDs. Existing H.264/AAC decoder tests remain.

## Input and networking
PS/2 wheel and Explorer protocols are negotiated by acknowledged sample rate sequences; the existing basic device protocol remains available. Wheel movement and all five button states are decoded; wheel dispatch is limited to focused Files, Browser and CodeDium windows. No USB/I2C/SPI HID endpoint driver is added in this release. QEMU TCG Intel 82544GC and 82545EM legacy NIC admission paths are added alongside RTL8139/82540EM/82574L; the Ethernet CI matrix checks real packets for all five device types. The physical DMA safety gate is unchanged. No claim of physical device verification.

## CodeDium SDK 1.2
32 local integer variables, 64 bounded repeats, 12 GUI actions. New commands:
- min NAME VALUE / max NAME VALUE
- clamp NAME LOW HIGH
- abs NAME / neg NAME / inc NAME / dec NAME
- swap NAME NAME
- unsetvar NAME

Signed 32-bit overflow, invalid ranges, missing variables and malformed commands are rejected. Repeat is atomic; unsetvar is intentionally not repeatable. Existing commands, FAPP/1 package metadata and the 4095-byte limit remain. Python and relay validators are updated in source but the production review service is not deployed by this change. Live external websites, YouTube playback, physical drivers and native UI acceptance must be assessed from their actual tests.

Base: Build101 commit f44cfdf1b274295963c21ea571f04b62b282dee2.
