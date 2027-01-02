# PS4 Pro milestone tracker

[Detailed plan and acceptance criteria](PS4-PRO-BRINGUP-PLAN.md) · [M1–M8 audit and PS4 test guide](ANTIGRAVITY-PS4-TEST.md) · Target 1.4.3

The PS4 Pro package session verified basic and native single-run reports and
rename journal append. PS4 staged Vulkan replay passed all 18 timed workloads,
and the 15-minute soak passed with 8,911 iterations. VideoOut completed its
30-minute run with zero color mismatches. A 49.2-second wait-bound gap leaves
timing repeatability open. [Console evidence](ANTIGRAVITY-PS4-TEST.md#ps4-pro-30-minute-videoout-result)

- [x] M0 Publish plan and record the hosted baseline at `d3797bc`.
- [ ] M1 Basic and native diagnostics on PS4 Pro.
  - [x] PS4 basic 11-suite and original native three-suite checks, plus the 900-second platform soak.
- [ ] M2 Required services, dependency provenance and console save safety.
  - [x] PS4 rename, replacement and directory sync. Hosted graphics input inventory and drift tests.
  - [x] [121 adapter providers, refreshed object audit and import classification](PLATFORM-SERVICE-COMPLETION.md#m2-build-checks).
  - [x] [Hosted codec header and shared-library inventory](M8-M9-BRINGUP.md#native-packet-playback-and-vulkan-verification).
  - [ ] Crash reporting integration, reviewed PS4 dependency and import baselines, native service and recovery runs, atomic no-replace and durability.
- [ ] M3 Production memory integration and hardware validation (M1, M2).
  - [x] Hosted watched writes into overlapping linear textures with rejected batch retry.
  - [x] [Owned native-page commit provider exercised by the pinned kernel](RUNTIME-LINK-GAP.md#local-runtime-link-preflight).
- [ ] M4 Production kernel and scheduling (M2, M3).
  - [x] [Hosted thread retirement, epoch resets and dispatch in the expanded native runner](ANTIGRAVITY-PS4-TEST.md#diagnostic-journals).
- [ ] M5 Loader, storage and complete runtime link (M3, M4).
  - [x] [Bounded read-order prediction and waste accounting](M5-M6-BRINGUP.md#learned-resource-order).
  - [x] Hosted atomic replacement and backup recovery using platform files.
  - [x] [Relocatable link preflight with strong and weak import checks](RUNTIME-LINK-GAP.md#local-runtime-link-preflight).
- [ ] M6 Graphics capability and draw benchmark (M1, M2).
  - [x] [PS4 VideoOut 30-minute run, flips and color readback](ANTIGRAVITY-PS4-TEST.md#ps4-pro-30-minute-videoout-result).
  - [x] [Hosted trace of the eight longest presentation intervals](ANTIGRAVITY-PS4-TEST.md#videoout-phase-trace).
  - [ ] VideoOut timing repeatability and direct host-memory import.
- [ ] M7 NVN and graphics replay (M3, M6).
  - [x] PS4 staged draw and readback across 18 workloads. Direct import failed.
  - [x] [Hosted layered BC1/BC3 replay, alias visibility and imported-memory comparison](M5-M6-BRINGUP.md#m7-layered-bc-replay-and-alias-visibility).
  - [x] [Hosted GPU block rendering for BC1 and BC3, including partial mip edges](M5-M6-BRINGUP.md#m7-gpu-block-render-passes).
  - [x] [Prioritized warmup admission under full-queue pressure](M5-M6-BRINGUP.md#m7-pipeline-warmup-under-queue-pressure).
  - [x] [Vulkan texture upload retry after injected submission rejection](M5-M6-BRINGUP.md#m7-texture-upload-retry).
  - [x] Hosted resource-driven pipeline promotion and decoded VP9 texture readback.
  - [ ] Production replay, guest resource lifetime and PS4 RADV qualification.
- [ ] M8 Controller, audio, video and services (M2, M4).
  - [x] [Native hosted Opus and VP9 decoding with audio-paced Vulkan replay](M8-M9-BRINGUP.md#native-packet-playback-and-vulkan-verification).
  - [x] [Hosted stereo buffer ownership and simulated 30-minute input and media session](M8-M9-BRINGUP.md#buffer-ownership-and-extended-playback).
- [ ] M9 Private boot through B13 (M5, M7, M8).
  - [x] [Pinned kernel sessions drain device-sized audio buffers before saving](M9-M10-REHEARSAL.md#pinned-kernel-session-recovery).
  - [x] [Three hosted synthetic launches with checkpoint timings, save and reload](M9-M10-REHEARSAL.md#m9-hosted-boot-session).
- [ ] M10 Correct gameplay for 60 minutes (M9).
  - [x] [Accelerated input and clock replay plus paired observation checker](M9-M10-REHEARSAL.md#m10-paired-observation-sheets).
- [ ] M11 Instrumentation and baseline traces (M10).
- [ ] M12 CPU and scheduler optimization (M11).
- [ ] M13 Renderer replay optimization (M11).
- [ ] M14 Memory and streaming qualification (M11).
- [ ] M15 Resolution and frame pacing (M12–M14).
- [ ] M16 PS4 Pro performance qualification (M15).
- [ ] M17 Stability and campaign qualification (M16).
- [ ] M18 Reproducible private build and rollback (M17).

## Verified checkpoints and remaining gates

The checklist above tracks full milestone acceptance. This table records completed work within milestones.

| Milestone | Verified checkpoint | Remaining gate |
| --- | --- | --- |
| M1 | First console basic diagnostic journal passed all 11 suites. The console platform soak passed at 900 seconds with 8,911 iterations. [Console observations](CONSOLE-DIAGNOSTIC-RUN.md#console-observations-and-remaining-acceptance) | Basic and native diagnostic append on relaunch |
| M2 | PS4 serialized rename, occupied-target refusal and directory sync passed. The hosted audit found 121 unique platform providers. The ten-suite native runner now includes recovery and CPU, module and process services. | [Remaining checks](PLATFORM-SERVICE-COMPLETION.md#m2-build-checks) |
| M3 | 16 KiB reservations, permissions, watched I/O, dirty tracking and quiescent invalidation. A hosted lazy thread-stack backing model rejects a 256 MiB guest request under the 64 MiB console limit, starts a 64 MiB request with 256 KiB committed and commits 64 KiB chunks on use without changing the fiber stacks. [Memory contracts](NATIVE-VM16.md) | Production layout integration and console backing and fault behavior |
| M4 | Pinned kernel cooperative scheduling, thread and handle lifetime, fiber exit and IPC. [Kernel contract](RUNTIME-DISPATCH.md#hosted-kernel) | Production scheduler integration and native interruption validation |
| M5 | [Integrated hosted startup](RUNTIME-DISPATCH.md#integrated-candidate-runtime) now connects cached synthetic module reads, manifest verification, sealed RELR data and symbol resolution to guest saves on both kernel candidates. Two module variants survive cold restarts across three dispatch modes. Eight invalid inputs fail before profile creation. Optional Zstandard staging adds two frame rejection cases. Hosted save recovery under the PS4 metadata and hard-link faults now covers clean restart and exits on both sides of the publication rename. Two cold launches verify the expected save generation, backup contents and transaction cleanup. Hosted atomic save publication, recovery after partial snapshot removal, profile lock and commit-snapshot equality models cover staged failure paths, stale slot cleanup, excluded startup aliases and duplicate backup suppression. Hosted ROMFS path reads use a bounded read-ahead cache, reject stale generations and detect corruption on cache hits. Rebuild and invalidation discard cached resources. Same-core IPC during storage I/O, ELF64 RELR, bounded Zstandard, resource-cache replay, synthetic module symbol resolution and synthetic version and module-set identity verification also pass. A private link input gate checks hashes of caller-supplied inputs without printing or copying them. [Save restart evidence](RUNTIME-DISPATCH.md#integrated-candidate-runtime) · [Loader and storage evidence](M5-M6-BRINGUP.md) | Integrate the save candidate into the console runtime, supply the private 1.4.3 layout and resource index, resolve production imports and run the console self-test |
| M6 | Hosted 100, 500, 1,000 and 2,500 draw workloads, depth, blending, compute, ordered submission, staged texture upload and sampler readback, format-feature selection and device-limit reporting, a conditional host-memory import contract, and a hosted headless-swapchain presentation probe with present timing and swapchain color readback, plus ps4-kit EBOOT build targets, and a hosted per-frame counter correlation model and probe line that attributes long presentation gaps to CPU replay, GPU execution or wait time without changing the baseline readbacks. [Graphics evidence](M5-M6-BRINGUP.md#m6-vulkan-draw-and-readback) Antigravity [built both graphics EBOOTs](ANTIGRAVITY-PS4-TEST.md#pipeline-warmup-probe-at-eaf9294) at `eaf9294` and reported passing OELF segment checks. Both linked executables reported 193 named undefined dynamic entries. The PS4 staged draw path passed the full 18-workload matrix. The 30-minute VideoOut run completed with stable reported heap and zero color mismatches. | Investigate the 49.2-second wait-bound gap and qualify direct host import |
| M7 | Hosted NVN block-linear conversion, uniform snapshots, bounded descriptor replay, and a live Vulkan test using pinned NVN texture entry points, cache-selected dirty regions and fence retirement. Hosted Vulkan also copies a boxed RGBA8 render target into NVN block-linear storage and verifies the stride and untouched bytes. A rendered two-color RGBA block is encoded to BC1, round-tripped through NVN storage, uploaded and sampled with matching pixels. Compressed readback checks block bytes, padding and untouched storage. Both Vulkan paths verify BC1 sampling after streaming a 2 KiB image through a 128-byte staging buffer and overwriting one block and identical replay after reloading the driver cache artifact across process launches, with corrupt-file recovery. A hosted model tracks compressed render-target block dirtiness in tile storage order with flight gating. Hosted NVN texture lifetime, GOB strip deswizzle and linear render-target stride models cover shared references, deferred release and strip-split layout equivalence. Hosted resident writeback coalescing, descriptor-plan split, SPIR-V cache framing and staging-pressure reserve, spare-block and trim models cover ordered overlap coalescing, regular/deferred binding order, cache-key identity and bounded staging memory under a synthetic budget. A hosted upload-batch lifecycle model covers begin and flush failure cleanup, pending and failed poll or wait retention, single staging release, timeline-query failure handling and spare-batch reuse. A hosted pipeline-state replay cache model covers full-state comparison under forced tag collisions, length separation, round-robin replacement order and repeated hash-keyed lookups. A hosted feedback-bounds model covers synthetic mesh, index, transform and projection bounds, block rounding and barrier-batch sharing rules. A hosted feedback-split model covers synthetic piece runs, box and surface overlap, spatial-grid DAG layering against brute-force layers and stable index reordering. [Graphics evidence](M5-M6-BRINGUP.md#m7-pipeline-cache-artifact-identity) | Full NVN command replay, guest memory and resource lifetime wiring, guest-driven compressed render-target writes, production cache wiring and RADV cache-hit qualification, PS4 frame timing |
| M8 | Hosted 48 kHz audio completion clock, pause and underrun checks, synthetic controller disconnect/reconnect, pad report decoding, stationary gyro calibration with missing-report handling, [external yaw check](PLATFORM-REUSE.md#optional-external-motion-check) and bounded rumble expiry, decoded Opus/VP9 timing replay, a bounded user profile and UI text locale model, English-keyed menu localization with format agreement, and input latency and A/V drift accounting. [Media rehearsal](M8-M9-BRINGUP.md#m8-playback-and-input) [RPLB00007](NX2JAGUAR.md) adds an isolated PS4 Pad and AudioOut path with hosted reblocking, downmix and failure checks. | Cross-build and console evidence for the device diagnostic, runtime motion and rumble integration, REV15 and runtime media integration, full services and console A/V latency |
| M9 | Synthetic B00–B13 journal and checker report the last success and first checkpoint without a successful completion, including abrupt exit and torn tail. [Boot rehearsal](M8-M9-BRINGUP.md#m9-checkpoint-journal) The [pinned kernel session](M9-M10-REHEARSAL.md#pinned-kernel-session-recovery) resumes through guest saves and verifies recovery on both sides of publication. | Private runtime integration, actual checkpoint observations, three cold boots and save/reload |
| M10 | Hosted CPU marker and sample clock checked for 108,000 updates. Independent replay matches all three saved generations across both synthetic module variants, including button continuity and 172,800,000 silent stereo frames. Manual comparison tool covers 13 scene categories. | Continuous 60-minute hardware session and same-revision reference review |
| M15 | Three hosted scene tiers at 720p, 648p and 540p, GPU-pressure hysteresis and fixed 1080p UI dimensions. [Pacing plan](PS4-PRO-BRINGUP-PLAN.md#m15--resolution-and-pacing) | Renderer integration, presentation pacing and measured game speed |

## Historical engineering checklist

The earlier five phases below use the original numbering. Use the tracker
above for new progress reports.

### Legacy M0 — Reproducible platform scaffold (started)

- [x] Record candidate revisions and missing recompiler dependency.
- [x] Add asset-free host/PS4 probe and standard-library tooling tests.
- [x] Respect and fingerprint the existing dirty kit without modifying it.
- [ ] Pin SDK/sysroot/Mesa artifacts, compiler and packaging-tool hashes.
- [ ] Add private-safe persistent result logging and an original boot screen.
  Bounded diagnostic journaling exists, now with checked flush checkpoints;
  original screen and console durability validation remain open. See
  [first package readiness](FIRST-PACKAGE.md) for the ordered package gates.
- [ ] Package with a distinct laboratory title ID, after identity/artwork review.
- [ ] Run on the user's console; record model, firmware, app memory access and clean close.

### Legacy M1 — Hardware correctness, no game files

Run kit-test first rather than duplicating its complete Vulkan suite. Establish
known-color presentation and readback, audio tone, controller input, allocation
budgets and exit/relaunch. Then add targeted 16 KiB page-boundary and alias tests,
mutex/condition-variable progress tests, and the exact ISA features required by
the lifted runtime. No unsafe fault probes or huge fixed mappings on the main app
until their teardown and conflict behavior are reviewed.

Gate: repeatable 15-minute synthetic session, bounded allocations, correct pixels,
working audio/input, no kernel/driver errors and correct relaunch.

### Legacy M2 — Select and adapt the game foundation

1. Fetch/audit PC source, preserve licensing and author rules. Inventory every OS,
   ISA and library dependency, not just the declared platform interface.
2. Compile synthetic lifted functions with local Clang 21/Jaguar flags; run upstream
   differential tests before changing generator/SIMD code. Inspect generated ISA.
3. Specify Orbis memory/write-tracking and guest-scheduler contracts. Use isolated
   tests for protection, aliasing, atomics and priority handoff.
4. Build an asset-free runtime selftest linked to the kit without duplicate wrappers.
5. Keep the old PS4 port as reference. Its exact licensed base is now recovered;
   all 14 selected PS4 units compile with matching Vulkan headers. Full linking,
   dependency provenance and console correctness remain open.

Hosted Actions compile five pinned runtime objects and relocatably link
them with the original adapters. Three other units require generated
headers. A [hosted contract](RUNTIME-DISPATCH.md#native-16-kib-rerouting)
now runs the dispatcher, host registry and filesystem together on a
migrating fiber. It checks native table updates and watched file transfers.
The guest scheduler, complete executable link and console selftest remain
open.

Gate: unit/selftests passing, documented memory budget and error paths; unsupported
services fail visibly rather than returning fabricated success.

### Legacy M3 — Private boot and correct baseline

After M2, use one authorized, version-verified dump locally. Boot title screen,
opening movie and one fixed save/scene. Validate save integrity, lighting,
shadows, water, CPU/GPU synchronization and stable audio. Keep original Switch
timing initially; do not hide slowness behind frame generation.

### Legacy M4 — Optimize measured bottlenecks

Capture cold/warm runs of the same scene, settings and exact binary. Report
frame-time p50/p95/p99, game speed, CPU game/replay/driver time, GPU timestamps,
draw/dispatch/barrier/submit counts, memory by pool and faults/compression costs.
Never equate GPU busy time with total frame time.

Evaluate generated-register caching, service fast paths, state/descriptor reuse,
safe uniform snapshots and bounded parallel replay in separate experiments.
Only then consider direct GPU commands or a different renderer. Preserve a
correct unoptimized baseline and compare picture/save behavior as well as speed.

No promise of 20/30 FPS. Stop or redesign if CPU time and memory cannot meet a
defensible budget. A faster incorrect image is not progress.
