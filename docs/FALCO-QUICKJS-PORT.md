# Full JavaScript engine port (reference phase)

QuickJS-ng v0.18.0 is pinned by commit d7215b0ad3fc2c562e8317fd9bca058fd4863804. The new worker source compiles the actual engine, not MiniWeb's interpreter. It deliberately excludes quickjs-libc and executes scripts against a bounded DOM snapshot, with a memory limit, interrupt quota, bounded microtask queue and transactional text extraction. CI tests classes, closures, Map, BigInt, regular expressions, typed arrays, promise jobs, DOM selection and script timeout.

This is a hosted reference target, not yet an enabled FalconOS native JS worker. Its next step is a reviewed CPL3 C runtime (heap, math, time, TLS-free libc, FPU handling), then persistent per-document event handling with bounded IPC and modern HTML/CSS APIs. Do not represent a successful reference run as a physical browser test. The native image worker uses separate actual CPU protection and pixel-decoding tests.
