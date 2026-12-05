# Build 115 — synchronized media controls and larger initial MSE staging

Base: verified Build 114 c9e34a550ae8d6a36ce3611e2f5b0e1cadc52042.

- Synchronized MP4/fMP4 left/right/home and clickable timeline seek to a validated AAC sample boundary, coalescing requests and waiting for the currently submitted PCM DMA buffer to finish. Encoder priming is excluded, prior AAC packet retained for decoder preroll, replay from end supported. No claim of sample-exact or instant seek; actual GUI playback still requires validation.
- Bounded MediaSource staging expands from 512 to 768 KiB per track, fetch pool 1 to 1.5 MiB, browser-only HTTP fetch body 768 KiB; all existing HTTPS, origin, memory and ordinary-timer checks remain. The private MSE event allowance is capped at 4096; other timer/microtask/watchdog limits unchanged.
- SourceBuffer.abort cancels a pending append, including an abort in updatestart, retains committed bytes and emits abort/updateend. End-of-stream still requires separate validated AVC Baseline and AAC-LC tracks and explicit playback gesture. This is not continuous MSE or full HTML media compatibility.
- Tests add seek boundary/priming/end clamp, aborted append order and exact payload preservation, oversized append rejection, and an actual encoded fragmented MP4 fixture padded with a valid free box to exceed 512 KiB. Full native ISO and live-site gates remain mandatory. Kernel reserve and IPC static assertions remain mandatory.

Still unsupported: persistent decoder and MSE, mainstream AVC Main/High, VP9/AV1/HEVC, general YouTube, large synchronized MP4 beyond 8 MiB, real-time 60 FPS and physical-device performance.
