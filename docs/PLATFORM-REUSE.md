# PS4 reference reuse: compatibility before adoption

The recovered older PS4 port and the pinned PC runtime do not share a platform
ABI. Replacing files by name would silently mix incompatible ownership and
scheduling models. This comparison is based on source inspection, not game boot.

| Area | Recovered PS4 reference | Current PC runtime contract | Safe next boundary |
|---|---|---|---|
| Thread lifecycle | `nx::plat::start_thread` returns no joinable handle, explicit stack size | `PlatThread` owns join/detach and timed join | Keep existing tested handles; do not forward lifecycle blindly |
| Guest memory | Fixed reservations, 64 KiB lazy chunks, faults/compression | Direct-pointer VM and separate owned native allocations | Do not confuse owned allocation with fixed guest address space |
| Scheduling | Host threads with affinity/priority and old kernel assumptions | Migratable fibers and asynchronous interruption interfaces | Old affinity calls do not implement new scheduler semantics |
| Input | `PadState`, `scePadReadState`, menu-controlled mappings | Input belongs above the low-level platform header | Reuse mapping behavior only after defining the receiving HID contract. The hosted pad motion contract covers synthetic calibration, scaled motion samples and bounded rumble expiry only |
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

## Super Mario Odyssey PS4 reference

Reviewed commit `015d9a43082343e5f15ef17ae99c0c959a59f5db`. The project's credits identify the pinned PC
runtime's upstream, TotK Recomp, as a source for its recompiler, runtime and
NVN frontend. Odyssey uses ps4-kit with RADV and VideoOut, similar to the
lab's M6 path. The top-level MIT license covers original project code.
Check component notices and compatibility before any source reuse.
[Credits](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/CREDITS.md) · [License](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/LICENSE) · [PS4 Vulkan platform](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/runtime/gfx/platform/gfx_platform_ps4.c)

| Milestone | Candidate | Lab acceptance check |
| --- | --- | --- |
| M7 | Count pipeline builds, staging uploads, recorder time, GPU waits and presentation separately. Keep a stable shader and fixed-state recipe so traces can identify pipeline misses. [Counters](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/runtime/gfx/perf_stats.h) · [Recipes and prewarm interface](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/runtime/gfx/pipe_ahead.h) | Start with the existing synthetic scenes. Compare identical GPU readbacks and frame counts with cold and warm runs. Bound queued warmup work and report misses. |
| M7 | The recorder owns the active command pool, descriptor pools and queue while processing an ordered ring. The producer drains the recorder before operations that reset or read back resources. GPU fences govern resource lifetime separately. [Recorder](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/runtime/gfx/vk_record.h) | Extend the lab's independent-worker probe with a bounded producer/recorder handoff. Verify ordering and backpressure with a full ring and ensure fence-gated reuse after the recorder drains. |
| M5 | Bind module images and resource metadata to a build identity. Compare read-ahead policies against a recorded or synthetic sequence while shrinking the cache under pressure. [Data identity interface](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/ps4/data_id.h) · [Hosted storage replay test](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/ps4/test_romfs_cache_linux.c) | Use synthetic fixtures to reject stale manifests, verify every read against the backing files and measure bytes retained after reclaim. |
| M6, M11 | Correlate per-frame CPU replay, GPU execution and wait time with the presentation trace. [Performance counters](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/runtime/gfx/perf_stats.h) | Preserve the current VideoOut run and its readbacks as the baseline. Add missing counters only where they explain gaps in that baseline. |

The hosted M7 pipeline warmup, M7 recorder-ring, M5 resource-index replay and
M6/M11 presentation counter contracts now cover recipe identity, bounded warmup,
bounded producer/recorder handoff with backpressure and fence-gated reuse,
synthetic cache reclaim, and per-frame attribution of long presentation gaps
to CPU replay, GPU execution or wait time without changing the baseline.
A separate hosted `lazy_stack_contract` models the reference platform layer's
lazy thread-stack backing policy against the lab's 64 MiB console stack limit.
The M8 `pad_motion_contract` covers synthetic controller calibration, scaled
motion samples and bounded rumble expiry without a device adapter, and
`pad_report_contract` decodes a synthetic report layout into the logical pad
sample and deadzone translation without defining a console HID format. The M7
`pipeline_cache_file_contract` checks a synthetic cache artifact envelope bound
to build, driver and GPU identity with header and blob checksums; real RADV
cache artifacts still need qualification on the target driver and GPU. The M5 `module_symbols_contract` checks a synthetic module export/import resolver,
and `module_manifest_contract` checks a synthetic version and module-set
identity gate, while the private module set and real runtime symbol resolution
remain gates.
The M7 `texture_cache_contract` checks a bounded texture cache model with dirty
rectangle merging, full-store invalidation, GPU-flight gating and idle-entry
eviction, while live NVN texture invalidation remains a gate.
The M7 `compressed_target_contract` checks synthetic 4x4 compressed block
dirtiness, 4x4 block tile ordering, partial-block writes, small-capacity
resolve refusal and GPU-flight gating, while real compressed render-target
writes remain a gate.
The M7 `pipeline_cache_store_contract` models publish failures for a persisted
cache artifact, including short write, failed flush, failed sync, skipped sync,
failed close and failed rename, and verifies that the previous artifact stays
readable after each failure.
The M8 `profile_service_contract` checks bounded UTF-8 UI text, locale fallback
and staged user profile updates. The M8 `av_sync_contract` accounts synthetic
input latency and audio/video drift against budgets over a bounded window.
Neither measures console service or device latency.
Odyssey's offline RADV cache workflow and real resource storage remain later
references. Its build guide
uses one ps4-kit revision to build the patched Mesa driver and another to
build the application. Its driver changes touch GPU virtual addresses,
buffer retirement and Fossilize cache storage. The lab currently pins kit
`e06a015`. Keep that baseline for the current console run. Qualify cache
artifacts against the effective driver build and GPU identity before
attempting reuse. [Build guide](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/docs/BUILDING.md#7-pipelines) · [Mesa patch](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/ps4/driver.patch)

Odyssey's reported PS4 Pro timings describe its own workload and configuration.
Use them as an example of what to record for the lab's console baselines.
Game-specific shader packs, pipeline records, read-ahead traces and tuning
values have different inputs from the lab's synthetic workloads.
[Upstream status](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/README.md#status)

## Mario Kart 8 Deluxe PS4 reference

Reviewed commit `7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b`. The credits
trace the runtime to the Odyssey port and NX2Jaguar. Its format table maps
NVN BC1–BC7 formats to Vulkan, and the release notes report compressed
render-target support. This gives M7 a concrete test path. The lab now
checks original BC1 blocks through upload, a block-aligned update and
sampling. Rendering into a compressed texture and broader format coverage
remain integration work.
[Credits](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/CREDITS.md) · [Format table](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/runtime/gfx/vk_formats.c) · [Release notes](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/README.md#whats-new-since-0004)

For M8, the report of controller input stalling until the controller
screen closed identifies a lifecycle case worth testing when applet and
controller services are wired together. Compare that behavior with the lab's
existing disconnect/reconnect checks. Use this project's timings as
workload-specific observations. The upstream notes record different tracks
between measurements and pre-recorded pipelines in the later build.
[Controller lifecycle and performance notes](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/README.md#does-it-work)

### Platform layer (same commit)

| Milestone | Finding | Effect on the lab |
| --- | --- | --- |
| M1, M16 | ps4-kit's packaging notes say a Pro gives an app without the Neo attribute its higher CPU clock only in Boost Mode. Neo mode also exposes a GPU that the kit's RADV does not describe. Odyssey ships without it and logs the measured clock. [Machine log](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/runtime/platform_ps4.c) | Keep `SFO_ATTRIBUTE=0x2`. Turn on Boost Mode and record the clock with console results. |
| M3, M4 | It asks the kit to back thread stacks of 32 MiB or more lazily, 256 KiB at first, for 256 MiB guest thread requests. | A candidate for the lab's 64 MiB console stack limit. The hosted `lazy_stack_contract` model rejects a 256 MiB request under the 64 MiB limit, admits a 64 MiB request with 256 KiB committed at first, and commits 64 KiB chunks on stack use. It creates no mappings and does not cover the lab's fiber stacks. Console backing remains untested. |
| M2 | Its save filesystem writes directly to the folder and its Commit command does nothing. Guest rename is libc `rename()`. | No evidence about directory sync or transactional saves. The lab's rename probe is still needed. |

## Eight-source compatibility recheck

The links pin the reviewed default branches. These are review snapshots.
The lab still builds against its existing source lock. The license observations
apply to project-owned files, with third-party terms checked separately before adoption.

| Source | Evidence and next use |
|---|---|
| [Odyssey](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/runtime/motion.c) and [Mario Kart](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/runtime/motion.c) | Best tested M8 candidate. Byte-identical motion.c, motion.h, motion_test.c, host_audio_ps4.c and audio_ps4_test.c across the two MIT projects. The motion module runs independently with libm. The audio sink needs their services, thread API and AudioOut. Its test exercises 240-frame writes against 256-frame device buffers, clock drift and starvation. Count these as one implementation. |
| [PC runtime](https://github.com/valentderah/totk-pc-recomp/blob/4d502eaa00c2af38cf192f66558fffe9da01c9df/runtime/motion_fusion.c) | MIT. Empty readings during sensor startup motivated an independent lab calibration test. The [comparison](https://github.com/valentderah/totk-pc-recomp/compare/a08476d1d70f9b88148bf60b630d14201d849fcb...4d502eaa00c2af38cf192f66558fffe9da01c9df) spans 790 commits. The new platform.h adds an int pointer for completion to plat_mem_written, plus profile locks and process tuning. Audit callers and partial write tracking before upgrading. |
| [ps4-kit](https://github.com/the-drk/ps4-kit/blob/a59130492a134443ba7ce747e56968127fe11142/gpu/ps4_vk_wsi.h) | MIT kit. Retain the VideoOut adapter boundary. Its queue ordering and flip ownership assumptions require a dedicated M6 trace before expanding queue use. |
| [Omni-Station](https://github.com/OlusenBg/Omni-Station/blob/040cf0f7bbf925e11582428876df4b39f0251eb4/code/eden/src/video_core/texture_cache/ps4_staging_split.h) | GPL-3.0-or-later file. Use as a test scenario only. M7 can compare bounded uploads split on compressed block rows against one upload under a constrained allocation budget. |
| [TOTKDroid](https://github.com/mamcjr/TOTKDroid/blob/61129a317e0a392becc5517fd7ba8fe183f021a8/tools/test_pipeline_cache_save.py) | MIT project. Useful M7 failure cases after the hosted cache round trip include a short write, failed flush, sync, close or rename. Check preservation of a previously readable cache on each failure. |
| [Weeping of the Empire](https://github.com/daniel-madrid-07/weeping-of-the-empire/blob/8c61da913b8a0d905f365d7766c970eee37628c1/engine/runtime/hle_hid.cpp) | MIT project. Its XInput and Windows GameInput paths illustrate why just one output backend should own vibration for a device. Those interfaces require a platform replacement. |
| [PS5 recomp](https://github.com/Cloudiny/totk-ps5-recomp/blob/0a7c426e64c8aa343dfbdc95b368d735ef935dc2/ps5/audio_ps5.c) | MIT project. Useful AudioOut initialization comparison. The single global port and desktop input stubs in input_host_ps5.c leave multi-stream ownership and PS4 pad polling open. |

### Optional external motion check

The unmodified shared motion module passed its upstream still, turns, tilt,
drift and shake cases on Linux under ASan/UBSan. The lab's separate adapter
test feeds biased synthetic data through calibration, converts degrees per
second to turns per second and checks both the angle and orientation matrix
after positive and negative 90-degree yaw. It assumes already aligned axes
and a flat gravity vector of (0, 0, -1) g. Hardware axis mapping, timing and
interaction with the module's longer-term drift correction remain open.

With MOTION_DIR pointing to the reviewed external runtime directory containing
motion.h and motion.c, run from the lab root. This optional check stays outside
default CTest and requires no other upstream files.

```sh
mkdir -p build
clang -std=c11 -march=btver2 -mno-avx2 -mno-fma -fsanitize=address,undefined \
  -fno-sanitize-recover=all -Isrc/experimental -I"$MOTION_DIR" \
  tests/external_motion_check.c src/experimental/pad_motion.c \
  "$MOTION_DIR/motion.c" -lm -o build/external-motion && build/external-motion
```
