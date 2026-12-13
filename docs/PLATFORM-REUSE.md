# PS4 reference reuse: compatibility before adoption

The recovered older PS4 port and the pinned PC runtime do not share a platform
ABI. Replacing files by name would silently mix incompatible ownership and
scheduling models. This comparison is based on source inspection, not game boot.

| Area | Recovered PS4 reference | Current PC runtime contract | Safe next boundary |
|---|---|---|---|
| Thread lifecycle | `nx::plat::start_thread` returns no joinable handle, explicit stack size | `PlatThread` owns join/detach and timed join | Keep existing tested handles; do not forward lifecycle blindly |
| Guest memory | Fixed reservations, 64 KiB lazy chunks, faults/compression | Direct-pointer VM and separate owned native allocations | Do not confuse owned allocation with fixed guest address space |
| Scheduling | Host threads with affinity/priority and old kernel assumptions | Migratable fibers and asynchronous interruption interfaces | Old affinity calls do not implement new scheduler semantics |
| Input | `PadState`, `scePadReadState`, menu-controlled mappings | Input belongs above the low-level platform header | Reuse mapping behavior only after defining the receiving HID contract |
| Audio | 48 kHz stereo buffers with completion callbacks | Separate audio runtime integration remains pending | Verify ownership, completion and shutdown before device adoption |
| Presentation | Legacy Vulkan WSI wraps queue submissions and strips binary semaphores | New renderer has independent synchronization expectations | Never substitute WSI without queue/synchronization tests |
| Boot drawing | Original software drawing plus external font/background files | No display integrated in the diagnostic | Source compilation does not validate artwork or VideoOut lifetime |
| Files | C++ `FILE*`, data/content roots and saves | Tested C platform descriptor/query contracts | Preserve descriptor ownership and never reuse game/save roots in probes |

## High-risk legacy behavior found during inspection

`runtime/src/ps4/ps4_vk_wsi.cpp` documents removing binary semaphore waits/signals
from submissions because of the historical single-queue PS4 driver path. That
assumes in-order work and VideoOut-managed image reuse. It is **not** a generic
Vulkan synchronization optimization, and must not be copied into a newer renderer
without verifying its queue topology, transfer/compute work and ownership rules.

`runtime/src/platform_ps4.cpp` combines pad polling, startup, affinity, lazy guest
memory and other responsibilities. Compiling it as a reference object is useful;
linking it into the newer runtime would also introduce its main/boot and memory
policies. Smaller adapters with explicit ownership are needed instead.

## Current executable versus compile evidence

- Hosted legacy synthetic tests exercise tiling, ASTC decoding and GPU selection.
- `tools/legacy_platform_audit.py` independently cross-compiles selected real
  legacy units with the existing SDK and inventories their unresolved imports.
  It never links or runs the objects, invents module tables or accesses game data.
- Neither proves console display, input/audio device behavior, guest boot or FPS.
- The original PC-runtime and diagnostic tests remain independent and unchanged.

The first local existing-SDK audit compiled platform startup, WSI, boot control,
boot drawing, menu, loader, memory, kernel, write-watch, HID and audio (11 units).
The three replay/draw/descriptor units failed against the installed Vulkan headers
on undefined newer Vulkan function-pointer types. No declarations were fabricated:
the port explicitly specifies Vulkan-Headers 1.4.357, now separately fetched into
an ignored private directory for a matching-header audit. Tag `v1.4.357` resolves
to commit `e3b1eec08173d6b825cd3ac88c885a63b621504a`. The installed SDK remains
unchanged. The audit supports this exact clean header checkout and records its
core-header hash. It refuses existing output directories to avoid stale objects.

The matching-header audit subsequently passed **all 14 units**, including replay,
draw and descriptors. A fresh rerun using the committed identity/output checks
also passed all 14. Evidence is retained in
`/root/totk-ps4-lab-build/legacy-platform-audit-v357-hardened/`; report SHA-256:
`b71cc3dddb48383bbe79327998583e0c06d7c60278aa3c6104f83a30d26572ff`.
This resolves the observed header compilation mismatch only, not driver ABI,
link completeness or synchronization correctness.

## Pinned dispatcher on 16 KiB pages

`tests/runtime_native_page_support.c` provides a hosted allocation/protection
model for the real unmodified PC dispatcher: anonymous allocations are aligned
to 16 KiB and the adapter sees a 16 KiB native page. The same dispatch contract
runs in all three runtime modes, including concurrent readers and the million-call
tail chain. Its reroute call must fail without changing the table because the
pinned `rt_dispatch_reroute` requests a 4 KiB protection change. No neighboring
permissions are widened. This is an explicit compatibility regression test,
**not a fix** or an implementation of PS4 guest VM/write tracking.

The synthetic dispatcher path can execute without rerouting; plugin tracing and
rerouting remain unsupported on the strict 16 KiB backend. A future adaptation
needs a reviewed native-granule contract and checked resealing failure handling;
the pinned rerouter currently ignores the reseal result.

The same hosted 16 KiB allocation model also has a three-mode target running
unmodified `hostfn.c` and `dispatch.c` together with the existing host-call contract:
linked registration tables, nested calls, observer/original routing, saved-state
restoration and 80,000 concurrent counted calls. It compiles locally; execution
must use a capable runner. Scheduler/loader callbacks are still synthetic and
this does not implement guest memory or a production runtime executable.

## Performance acceptance

Improvement must preserve the same scene, resolution/settings and correctness
checks, then compare guest CPU time, draw replay, GPU work, frame-time distribution
and peak memory on the same console. Report median and slow frames separately.
Texture-layout hosted timing is not a proxy for Jaguar draw replay throughput.
No compression, aggressive affinity or multi-core recording defaults change here.
