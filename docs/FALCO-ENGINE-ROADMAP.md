# Falco first — engineering acceptance gates

Priority order: Falco, native Publish, Update, physical RTL8723BE, Desktop. No new Discover features during the Falco phase.

## Build48
- Fix repeated TCP source-port reuse: use a fresh ephemeral local port for each HTTPS socket, reject stale resets, and verify with a packet-level host model.
- In the opt-in UEFI Ring-3 test only: hardware NX stack, read-only user text, guard and supervisor page protection, fault recovery, timer-enforced execution deadline, syscall control separated from return values, restore kernel interrupt flags.
- The existing MiniWeb UI still uses its old bounded renderer. The opt-in sandbox is not yet the browser renderer, does not have per-process address spaces, a heap, full SIMD/FPU context switching, file descriptors or a general ELF runtime.

## Next Falco gates (not completed)
1. Dedicated address spaces, allocator, multipage ELF segments, explicit syscall/IPC, W^X mappings, FPU state, timer scheduling and fault cleanup.
2. Port a complete maintained JS engine such as QuickJS-ng; run without filesystem, network, process or native module access from scripts. Use bounded DOM IPC and event queues. Verify standards tests and adversarial inputs.
3. Port real PNG/JPEG/WebP decoders into the renderer worker with size/memory limits and malformed input tests.
4. Implement HTML5 tokenizer/tree construction, CSS cascade/layout/painting, text and font shaping, form events and navigation policies. Pass local fixtures and real live HTTPS pages. No host-rendered page screenshot or simulated success is a substitute.
5. Integrate native worker into Falco, validate crash/timeout recovery, separate origins and certificate-verified downloads, and run real QEMU UI and physical-device smoke tests. Do not mark Falco complete until these pass.

The previous Build47 CI screenshot reports HTTPS TCP connection failed after the correct URL was entered. Port reuse is a plausible transport fault; the next live QEMU test must verify the result.
