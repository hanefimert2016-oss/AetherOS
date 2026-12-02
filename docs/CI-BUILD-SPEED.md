# FalconOS CI acceleration
Build 15 was observed spending several minutes in dependency installation.
Avoid unconditional apt metadata updates and install only missing packages.
Limit network retries/timeouts, consolidate Python dependencies, cache pip
downloads and use ccache keyed by source revision with fallback reuse.
Cache generated GLB frames using source/script/Makefile/workflow hashes.
Build at up to four parallel compiler jobs. Retain full animation, Wi-Fi,
native ABI, paging, PS/2 tests, ISO verification and QEMU installer checks.
Disable reusable compilation/animation caches for external driver overlays.
The first run can still be slower while warming caches. No speedup figure
is claimed until measured. The existing Build 15 job is not cancelled.
