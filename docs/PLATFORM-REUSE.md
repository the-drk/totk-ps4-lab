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
The M7 `nvn_texture_lifetime_contract`, `gob_deswizzle_contract` and
`linear_target_contract` cover synthetic shared texture references and deferred
release, whole-versus-strip GOB deswizzle and linear render-target stride
handling. The M7 `resident_writeback_contract` covers ordered overlapping
resident writebacks, exact-repeat coalescing within a sequence and
non-resident growth. The M7 `descriptor_plan_contract` compares a
regular/deferred descriptor-set split with a two-pass reference over random and
boundary bindings. The M7 `spirv_cache_contract` checks SPIR-V header and
instruction framing plus source-key hash separation. The M7
`staging_pressure_contract` models the Mario Kart 8 Deluxe reserve, spare-block
and trim pattern with a synthetic device budget, optional staging limits and
idle block trimming.
The M8 `profile_service_contract` checks bounded UTF-8 UI text, locale fallback
and staged user profile updates. The M8 `menu_localization_contract` covers the
Mario Kart menu-localization pattern keyed by English UI text with synthetic
rows, generation-cached language resolution, unsupported system-language
fallback and printf format agreement. No game-specific menu strings were
imported. The M8 `av_sync_contract` accounts synthetic input latency and
audio/video drift against budgets over a bounded window. The M7
`upload_lifecycle_contract` covers the PC runtime upload-failure check pattern
with synthetic batches, injected begin and flush faults, pending and failed
poll or wait retention, single staging release, failed timeline queries and
spare-batch reuse. The M7 `pipeline_state_cache_contract` covers the PC runtime
pipeline-cache check pattern with synthetic set-associative state entries,
full-state comparison under forced tag collisions, length separation,
round-robin replacement order and repeated hash-keyed lookups. The M7
`feedback_bounds_contract` covers the PC runtime `vk_feedback_bounds.h`
pattern with synthetic binary16 decoding, mesh and index bounds, affine box
transform and projection rejection paths, block rounding and barrier-batch
sharing rules. The M7 `feedback_split_contract` covers the PC runtime
`vk_feedback_split.h` pattern with synthetic piece runs, box and surface
overlap, spatial-grid DAG layering against brute-force layers and stable index
reordering. None of these measures console service or device latency.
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

### Follow-up after layered BC transfers

The default branch still points to `7e2638a`. The [MIT license](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/LICENSE)
covers the project's own code. Check third-party notices separately.
This review imported no source into the lab.

**M7 GPU block writes.** The [backend](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/runtime/gfx/vk_backend.c#L2490-L2593)
handles a shader that already produces packed blocks. For one mip and layer
it creates a temporary color attachment with one texel per 4 × 4 block.
It copies existing blocks through a buffer into the attachment before
drawing and transfers them back at pass end. Loading first preserves
untouched blocks. This technique requires a producer of valid block data.
It cannot automatically compress ordinary RGBA output.

The [lab transfer fixture](M5-M6-BRINGUP.md#m7-layered-bc-replay-and-alias-visibility)
already covers padded BC1 and BC3 transfers. A useful next test would render
one synthetic block into the middle layer of the 9 × 5 array using a 3 × 2
attachment. Try R32G32_UINT for BC1 and R32G32B32A32_UINT for BC3. Compare
the changed block, the five untouched blocks and both neighboring layers,
then sample the resulting colors. Repeat at a nonzero mip. Fence temporary
storage and [invalidate pending destinations on destruction](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/runtime/gfx/vk_backend.c#L8008-L8012).
A Vulkan format query on llvmpipe LLVM 19.1.7 accepted both optimal integer
attachments with transfer source and destination usage, plus both sampled BC
formats with both transfer usages. This was a capability check only. The [subsequent hosted render test](M5-M6-BRINGUP.md#m7-gpu-block-render-passes)
exercises the clipped edge at both mip levels. PS4 support remains unverified.

**M4 allocator conflict.** The [emergency reserve](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/runtime/gfx/vk_backend.c#L8120-L8136)
can release 24 MiB via [dev_free](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/runtime/gfx/vk_backend.c#L722-L726),
which calls `vkFreeMemory`. Do not adapt that callback directly to the newer
kit's [patch 0037](#m4-and-m6-driver-compatibility). It prohibits Vulkan calls
inside the callback because RADV locks may be held. Test reclaiming unused
direct memory outside Vulkan and defer GPU cleanup to a safe point. The
reserve size needs independent measurement.

**M7 warmup.** [pipe_ahead.h](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/runtime/gfx/pipe_ahead.h) distinguishes
previously drawn or created programs, file-load hints and predictions.
Test priority under a full four-entry lab queue using synthetic file events.
A prediction must never displace a required draw. Track rejected hints,
late builds and stalls separately across identical cold and warm workloads.

**M8 localization.** Compiled the upstream [standalone test](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/tests/menu_lang_test.c)
with its [two synthetic profile defines](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/tests/test_menu_lang.py) on Linux
under Clang ASan and UBSan. Rows, format strings, lengths and language
selection passed. Controller and settings calls are stubbed. Applet input
recovery remains untested.

### Platform layer (same commit)

| Milestone | Finding | Effect on the lab |
| --- | --- | --- |
| M1, M16 | ps4-kit's packaging notes say a Pro gives an app without the Neo attribute its higher CPU clock only in Boost Mode. Neo mode also exposes a GPU that the kit's RADV does not describe. Odyssey ships without it and logs the measured clock. [Machine log](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/runtime/platform_ps4.c) | Keep `SFO_ATTRIBUTE=0x2`. Turn on Boost Mode and record the clock with console results. |
| M3, M4 | It asks the kit to back thread stacks of 32 MiB or more lazily, 256 KiB at first, for 256 MiB guest thread requests. | A candidate for the lab's 64 MiB console stack limit. The hosted `lazy_stack_contract` model rejects a 256 MiB request under the 64 MiB limit, admits a 64 MiB request with 256 KiB committed at first, and commits 64 KiB chunks on stack use. It creates no mappings and does not cover the lab's fiber stacks. Console backing remains untested. |
| M2 | Its save filesystem writes directly to the folder and its Commit command does nothing. Guest rename is libc `rename()`. | No evidence about directory sync or transactional saves. The lab's rename probe is still needed. |

## Eight-source compatibility recheck

Rechecked 2026-12-31 from read-only clones of the default branches. The links
pin the reviewed commits. These are review snapshots; the lab still builds
against its existing source lock. License notes cover project-owned files;
check third-party terms and file-level SPDX headers before adoption.

| Milestone | Source (reviewed commit) | Usable code or test pattern | Boundary before adoption |
|---|---|---|---|
| M2, M5 | [PC runtime platform](https://github.com/valentderah/totk-pc-recomp/blob/4d502eaa00c2af38cf192f66558fffe9da01c9df/runtime/platform/platform.h) (MIT) | New `plat_profile_lock`, revised atomic write/link fallback, [atomic write check](https://github.com/valentderah/totk-pc-recomp/blob/4d502eaa00c2af38cf192f66558fffe9da01c9df/tests/linux_atomic_write_check.c), [save recovery](https://github.com/valentderah/totk-pc-recomp/blob/4d502eaa00c2af38cf192f66558fffe9da01c9df/tests/save_recovery_test.py) and [profile lock checks](https://github.com/valentderah/totk-pc-recomp/blob/4d502eaa00c2af38cf192f66558fffe9da01c9df/tests/profile_lock_check.py). | The pin stays at `a08476d` (790 commits behind). Audit `plat_mem_written` callers and partial-write tracking before a controlled upgrade. |
| M7, M8 | [PC runtime motion](https://github.com/valentderah/totk-pc-recomp/blob/4d502eaa00c2af38cf192f66558fffe9da01c9df/runtime/motion_fusion.c) (MIT) | Its calibration timeout now advances on valid readings only; our separate hosted model already covers missing-report handling. [Feedback split](https://github.com/valentderah/totk-pc-recomp/blob/4d502eaa00c2af38cf192f66558fffe9da01c9df/runtime/vk_feedback_split.h), [bounds](https://github.com/valentderah/totk-pc-recomp/blob/4d502eaa00c2af38cf192f66558fffe9da01c9df/runtime/vk_feedback_bounds.h), [MVID](https://github.com/valentderah/totk-pc-recomp/blob/4d502eaa00c2af38cf192f66558fffe9da01c9df/runtime/vk_mvid.h) and [upload failure](https://github.com/valentderah/totk-pc-recomp/blob/4d502eaa00c2af38cf192f66558fffe9da01c9df/tests/upload_failure_check.py) / [pipeline cache](https://github.com/valentderah/totk-pc-recomp/blob/4d502eaa00c2af38cf192f66558fffe9da01c9df/tests/pipe_cache_check.py) checks are device-free C/Python candidates. The upload-failure and pipeline-cache patterns now have the hosted
`upload_lifecycle_contract` and `pipeline_state_cache_contract`, the
feedback-bounds pattern has `feedback_bounds_contract`, and the feedback-split
pattern has `feedback_split_contract`. | Replay-splitting heuristics and upstream tests are not a substitute for the lab's live NVN path or real compressed-target writes. |
| M4, M6, M7 | [ps4-kit](https://github.com/the-drk/ps4-kit/blob/a59130492a134443ba7ce747e56968127fe11142/gpu/ps4_vk_wsi.h) (MIT) | Kit head adds async [window frame hooks and GPU load query](https://github.com/the-drk/ps4-kit/blob/a59130492a134443ba7ce747e56968127fe11142/gpu/ps4_vk_wsi.h), mutable-format swapchain support, [starvation guard](https://github.com/the-drk/ps4-kit/blob/a59130492a134443ba7ce747e56968127fe11142/runtime/ps4_kstate.c) and [lazy thread stacks](https://github.com/the-drk/ps4-kit/blob/a59130492a134443ba7ce747e56968127fe11142/runtime/ps4_kit.h), plus [overflow plan](https://github.com/the-drk/ps4-kit/blob/a59130492a134443ba7ce747e56968127fe11142/runtime/ps4_overflow_plan.h) and [signal hold](https://github.com/the-drk/ps4-kit/blob/a59130492a134443ba7ce747e56968127fe11142/tests/signals/hold_test.cpp) tests. | Keep `e06a015` as the console baseline for now. Qualify a kit update separately; VideoOut queue ordering and flip ownership still need an M6 trace. |
| M7, M11 | [Omni-Station](https://github.com/OlusenBg/Omni-Station/blob/040cf0f7bbf925e11582428876df4b39f0251eb4/code/eden/src/video_core/texture_cache/ps4_staging_split.h) (GPL-3.0-or-later) | Use as a test scenario only: [split upload/download and buffer-copy test](https://github.com/OlusenBg/Omni-Station/blob/040cf0f7bbf925e11582428876df4b39f0251eb4/code/tools/staging-split-test/split_test.cpp) compares bounded chunks against whole copies across formats, mips and layers; Pro GPU patches cover 4-SE/Hawaii workarounds. | Do not copy GPL code into the MIT lab. Frame-generation flow tests are not a baseline replacement; measure uncapped rendering first. |
| M2, M5, M8 | [Weeping of the Empire](https://github.com/daniel-madrid-07/weeping-of-the-empire/blob/8c61da913b8a0d905f365d7766c970eee37628c1/engine/runtime/save_tree.h) (MIT) | `save_tree.h` checks whether a commit snapshot equals the committed save, avoiding duplicate backup churn. [HID](https://github.com/daniel-madrid-07/weeping-of-the-empire/blob/8c61da913b8a0d905f365d7766c970eee37628c1/engine/runtime/hle_hid.cpp) and audio show single-owner vibration and renderer/sink ownership. | Windows-only paths need a platform replacement. Treat save and input behavior as design references, not portable implementations. |
| M8 | [PS5 recomp](https://github.com/Cloudiny/totk-ps5-recomp/blob/0a7c426e64c8aa343dfbdc95b368d735ef935dc2/ps5/audio_ps5.c) (MIT top level; some `ps5/port_*` files GPL-3.0-or-later) | `audio_ps5.c` remains a small AudioOut initialization comparison; [input stubs](https://github.com/Cloudiny/totk-ps5-recomp/blob/0a7c426e64c8aa343dfbdc95b368d735ef935dc2/ps5/input_host_ps5.c) and platform thread code show PS5 boundary differences. | PS5-only APIs and GPL-licensed `port_heap_guard_ps5.c`, `port_fast_mem_ps5.c`, `port_clock_wrap_ps5.c` and `port_lock_ps5.h` are not PS4 candidates. Single global audio handle leaves multi-stream ownership open. |
| M5, M7 | [TOTKDroid](https://github.com/mamcjr/TOTKDroid/blob/61129a317e0a392becc5517fd7ba8fe183f021a8/tools/test_nvn_lifetime.c) (MIT own code; LSFG folder GPL-3.0-or-later) | Strong hosted-test source: [NVN texture lifetime/refcounts](https://github.com/mamcjr/TOTKDroid/blob/61129a317e0a392becc5517fd7ba8fe183f021a8/tools/test_nvn_lifetime.c), [GOB strip deswizzle](https://github.com/mamcjr/TOTKDroid/blob/61129a317e0a392becc5517fd7ba8fe183f021a8/tools/test_bc_strip_deswizzle.c), [linear RT upload](https://github.com/mamcjr/TOTKDroid/blob/61129a317e0a392becc5517fd7ba8fe183f021a8/tools/test_linear_rt_upload.py), [writeback coalescing](https://github.com/mamcjr/TOTKDroid/blob/61129a317e0a392becc5517fd7ba8fe183f021a8/tools/test_resident_writeback.py), [cache save faults](https://github.com/mamcjr/TOTKDroid/blob/61129a317e0a392becc5517fd7ba8fe183f021a8/tools/test_pipeline_cache_save.py), [SPIR-V cache framing](https://github.com/mamcjr/TOTKDroid/blob/61129a317e0a392becc5517fd7ba8fe183f021a8/tools/test_shader_cache.py), [ROMFS index invalidation](https://github.com/mamcjr/TOTKDroid/blob/61129a317e0a392becc5517fd7ba8fe183f021a8/tools/test_romfs_index.py) and descriptor-plan checks. | Our hosted cache store already covers the basic save failure set. Copy only MIT files with attribution and check file-level provenance; avoid the GPL LSFG folder. |
| M5, M7, M8 | [Odyssey](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/runtime/motion.c) and [Mario Kart](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/runtime/motion.c) (MIT) | Best tested M8 motion/audio pair; byte-identical motion module and AudioOut sink tests. Additional reusable patterns: [staging pressure](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/tests/check_staging_pressure.py) (reserve/spare block/trim), [AudioOut drift test](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/tests/audio_ps4_test.c), [menu localization](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/runtime/menu_lang.c) keyed by English UI text, [BC format table](https://github.com/thiago-ps4port/Mario-Kart-8-Deluxe-PS4/blob/7e2638a2ae7ea9541798fec9ac6fd3cecf12cf3b/runtime/gfx/vk_formats.c), and [perf counters](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/runtime/gfx/perf_stats.h). | Count motion as one implementation. Audio sink needs their services and thread API. Do not import game-specific menu strings. Their build guide pins different kit revisions; qualify cache artifacts against the effective driver build and GPU. |

The M2/M5 hosted `save_atomic_contract`, `save_recovery_contract` and
`profile_lock_contract` now cover the upstream MIT save atomic-write,
save-recovery and profile-lock check patterns with original synthetic models.
They check flush, sync, close, link and rename failure paths, snapshot
promotion with a protected stale slot, and profile lock aliases, forced exit
and an unavailable lock path. The M2/M5 `save_snapshot_contract` covers the
Weeping of the Empire commit-snapshot equality pattern, skipping duplicate
commit and backup work. The M5 `romfs_index_contract` covers the TOTKDroid
ROMFS index invalidation pattern, rejecting malformed tables and stale
generations. The M7 hosted contracts cover the TOTKDroid NVN lifetime, GOB
strip deswizzle, linear render-target, resident writeback coalescing,
descriptor-plan and SPIR-V cache framing patterns with original synthetic
models. The M8 hosted contracts cover the Mario Kart staging-pressure and
menu-localization patterns with original synthetic models. No external code
was copied in this recheck.

Recommended next reuse, in order: evaluate a controlled kit update after the
current console baseline for the async present hooks and GPU load measurement.
The source pin stays at `a08476d`, so the upstream save and profile changes
still need a separate upgrade audit, and the console save durability gate
remains open. The PC runtime upload-failure, pipeline-cache, feedback-bounds and
feedback-split patterns now have the hosted `upload_lifecycle_contract`,
`pipeline_state_cache_contract`, `feedback_bounds_contract` and
`feedback_split_contract`; real RADV cache-hit qualification on the console
remains open. MVID matching remains a device-free candidate for a later hosted
check.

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

## Odyssey `hle_scan.py` compatibility check

`tools/hle_compat_probe.py --smo CHECKOUT` runs the `hle_scan.py` of Super-Mario-Odyssey-PS4 (checked at `015d9a4`) on
the output of the pinned pc-recomp generator for a made-up two-function module. It needs clang, `llvm-objcopy`,
Python with numpy and lz4, and `refs/pc-recomp`. It is a manual check, not part of CI, and vendors no upstream code.

Result on x86-64 Linux:

- The scanner reads the generator's `layout.json`, `manifest.json` and `<mod>_table.c` unchanged.
- The hooks need no generator change: `gen.py --fn-enter-all` puts `FN_ENTER` in every function, and a force-included
  header of a few lines redirects it to the scanner's per-function macros.
- A learned byte-copy function ran both lifted and through a native replacement with the expected result.

Not shown: that any shipped signature matches a TOTK routine (the probe learns its own), that the upstream native
routines or PLT sites work with this runtime, that the hooks compile with PS4 flags, or any speed gain. Real use also
needs relocated module images (the probe's module has no relocations) and the project's own private game files.
Any code taken from that project needs its MIT notice.

## Odyssey credits follow-up

[Credits reviewed at 015d9a4](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/CREDITS.md).
This review covers the linked GitHub projects. Only the standalone pitch
helper was executed. No external code was added or dependency pin changed.

### M7 copy layout and coherence

The strongest small candidate is the MIT [d2r-mobile pitch helper](https://github.com/jhaizhou-ops/d2r-mobile/blob/13fe1eddf8377c59b90ee943922cf340d875abcb/dm/gfx/nvn/nvn_copy_pitch.h).
Its [C test](https://github.com/jhaizhou-ops/d2r-mobile/blob/13fe1eddf8377c59b90ee943922cf340d875abcb/dm/gfx/tests/t_copy_pitch.c)
passed standalone on Linux with UBSan. A separate Python integer calculation
agreed on success or rejection and every accepted row, image and extent
across 4,800 cases. The Cartesian product used 4 × 4 blocks, widths
1/4/5/9/257, heights 1/4/7/33, depths 0/1/3/7, bytes per block 8/16,
row strides -1/0/32/64/128/INT64_MAX and image strides -1/0/64/256/INT64_MAX.
Zero stride selects tight packing and zero depth counts as one layer.

Use this as an independent comparison for layered compressed transfers.
For 9 × 5 × 3 at 16 bytes per block the tight row/image/extent are
48/96/288 bytes. With 64/256 strides the allocation extent is 768 bytes,
but the last payload ends at byte offset 624 exclusive. Test both limits
and preserve padding. Do not assume every API requires the trailing padding.
The existing linear target test addresses a different question about builder
stride. Preserve MIT notices if adopting the helper.

- [nxnative alias test](https://github.com/seedds/nxnative/blob/b70d5eefabf5e4bafcf5c41bd50e70c238f5343a/dm/gfx/tests/t_copy_alias.m)
  and [compressed copy test](https://github.com/seedds/nxnative/blob/b70d5eefabf5e4bafcf5c41bd50e70c238f5343a/dm/gfx/tests/t_compressed_copy.m)
  are MIT Metal tests. Reproduce the ordering checks on Vulkan with synthetic
  bytes, especially a write through one view followed by a read through an
  alias. Keep the Apple backend out of the build.
- [LASRecomp differential tests](https://github.com/peiikai/LASRecomp/blob/f637469b2d36ad392f7299983702b102fd54ba86/tools/test_astc.c)
  compare synthetic ASTC blocks with Arm astcenc. Use the MIT test design
  with a separately pinned host reference and the existing decoder. The
  lab's PC pin already includes serial and threaded ASTC implementations.
- [deko3d](https://github.com/devkitPro/deko3d/blob/373bfd43d8b2d805fa2eb7d406dbb823032df958/source/dk_image.cpp)
  (zlib) supplies a second reference for mip dimensions in block units.
  MacNativeGames carries multiple game-specific copies of d2r graphics.
  Prefer the smaller upstream tests. [PC upstream](https://github.com/valentderah/totk-pc-recomp/compare/a08476d1d70f9b88148bf60b630d14201d849fcb...4d502eaa00c2af38cf192f66558fffe9da01c9df)
  was 790 commits ahead of the lab pin. Review individual changes separately.

### M4 and M6 driver compatibility

Both kit repositories resolved to a591304, [18 commits beyond the pin](https://github.com/the-drk/ps4-kit/compare/e06a0151b4cf139b4184152061d57d43a1476cd9...a59130492a134443ba7ce747e56968127fe11142).
[Kit patch 0037](https://github.com/iHaiDeeZ/ps4-kit/blob/a59130492a134443ba7ce747e56968127fe11142/gpu/mesa-patches/0037-PS4-ac_ps4_reclaim_memory-the-app-is-asked-for-memor.patch)
and [Odyssey's driver patch](https://github.com/iHaiDeeZ/Super-Mario-Odyssey-PS4/blob/015d9a43082343e5f15ef17ae99c0c959a59f5db/ps4/driver.patch)
both edit the same bad9a36 base of ac_ps4_drm.c around buffer allocation.
The kit requests a byte count via ac_ps4_reclaim_memory(size). Odyssey uses
ac_ps4_app_give() as a boolean. Avoid stacking these changes blindly.
Test a single callback contract under simulated allocation failure first.
The kit callback can run while RADV holds locks. Never call Vulkan there.
Only count direct memory actually returned to the shared pool. Evicting
entries from the hosted byte cache alone cannot satisfy that requirement.

### Other dependencies

[FSR 1](https://github.com/GPUOpen-Effects/FidelityFX-FSR/blob/a21ffb8f6c13233ba336352bdff293894c706575/ffx-fsr/ffx_fsr1.h)
(MIT) is a candidate for a synthetic 540p/720p scene upscale before the
full-resolution UI pass. Measure its GPU cost separately. Defer FidelityFX
SDK optical flow and ps5-fgng until native frame timing is known. The latter
has a GPLv3 project license, so verify any MIT exception per file.
OpenOrbis, PacBrew and LibOrbisPkg remain build and validation dependencies.
KhronosGroup is an organization link. PromptFont is an optional OFL glyph
source. None establishes hardware performance or closes a runtime gate.
