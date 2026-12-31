# PS4 Pro milestone tracker

[Detailed plan and acceptance criteria](PS4-PRO-BRINGUP-PLAN.md) · [M1–M7 audit and PS4 test guide](ANTIGRAVITY-PS4-TEST.md) · Target 1.4.3

- [x] M0 Publish plan and record the hosted baseline at `d3797bc`.
- [ ] M1 Basic and native diagnostics on PS4 Pro.
- [ ] M2 Required services, dependency provenance and console save safety.
- [ ] M3 Production memory integration and hardware validation (M1, M2).
- [ ] M4 Production kernel and scheduling (M2, M3).
- [ ] M5 Loader, storage and complete runtime link (M3, M4).
- [ ] M6 Graphics capability and draw benchmark (M1, M2).
- [ ] M7 NVN and graphics replay (M3, M6).
- [ ] M8 Controller, audio, video and services (M2, M4).
- [ ] M9 Private boot through B13 (M5, M7, M8).
- [ ] M10 Correct gameplay for 60 minutes (M9).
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
| M1 | First console basic diagnostic journal passed all 11 suites. A separate platform soak target passed the short hosted check. [Console observations](CONSOLE-DIAGNOSTIC-RUN.md#console-observations-and-remaining-acceptance) | Basic diagnostic append on relaunch, native diagnostic and 15-minute soak acceptance |
| M2 | The schema 4 console probe passed rename, occupied-destination refusal, directory sync, directory listing size, file identity size, mapped payload and whole-file read. Seeking verified five bytes while stat and fstat reported eight. [Rename evidence](ANTIGRAVITY-PS4-TEST.md#first-rename-result) | Existing journal append on console, remaining adapters, effective dependency capture and console save durability |
| M3 | 16 KiB reservations, permissions, watched I/O, dirty tracking and quiescent invalidation. A hosted lazy thread-stack backing model rejects a 256 MiB guest request under the 64 MiB console limit, starts a 64 MiB request with 256 KiB committed and commits 64 KiB chunks on use without changing the fiber stacks. [Memory contracts](NATIVE-VM16.md) | Production layout integration and console backing and fault behavior |
| M4 | Pinned kernel cooperative scheduling, thread and handle lifetime, fiber exit and IPC. [Kernel contract](RUNTIME-DISPATCH.md#hosted-kernel) | Production scheduler integration and native interruption validation |
| M5 | Combined hosted runtime verifies same-core IPC during blocking storage I/O and save persistence across fresh launches. A separate backport candidate preserves the newest save when older-generation cleanup fails. The hosted kernel also runs with the combined save candidate and inheritance fix, including the PS4 rename candidate. ELF64 RELR, bounded file-backed Zstandard, a build-bound resource index replay with backing checksums, read-ahead comparison and bounded cache reclaim, and a synthetic module symbol resolver for exports, imports, weak imports and failure rules also pass. [Loader and storage evidence](M5-M6-BRINGUP.md) | Carry the integrated save candidate into the console link, private 1.4.3 layout and resource index, real runtime symbol resolution, full runtime link and console self-test |
| M6 | Hosted 100, 500, 1,000 and 2,500 draw workloads, depth, blending, compute, ordered submission, staged texture upload and sampler readback, format-feature selection and device-limit reporting, a conditional host-memory import contract, and a hosted headless-swapchain presentation probe with present timing and swapchain color readback, plus ps4-kit EBOOT build targets, and a hosted per-frame counter correlation model and probe line that attributes long presentation gaps to CPU replay, GPU execution or wait time without changing the baseline readbacks. [Graphics evidence](M5-M6-BRINGUP.md#m6-vulkan-draw-and-readback) | PS4 cross-build, console host-memory behavior and the 30-minute console VideoOut presentation run |
| M7 | Hosted uniform snapshots with 38 rewrites, pinned NVN block-linear conversion, double-buffered Vulkan replay with dirty uploads, clean texture reuse, independent recording workers and ordered submission, a bounded producer/recorder ring with full-ring backpressure and fence-gated reuse, a bounded pipeline warmup model keyed by build, driver, SPIR-V and state with cold-miss and warm-hit reporting in both draw probes, and a cache artifact envelope bound to build, driver and GPU identity with header and blob checksums. Synthetic shaders pass Vulkan 1.1 SPIR-V validation. [Texture and snapshot contracts](M5-M6-BRINGUP.md#m7-mid-pass-uniform-snapshots) | Real NVN producer integration, live texture cache invalidation, real driver cache artifact qualification and PS4 frame timing |
| M8 | Hosted 48 kHz audio completion clock, pause and underrun checks, synthetic controller disconnect/reconnect, motion calibration and bounded rumble expiry, and decoded Opus/VP9 timing replay. [Media rehearsal](M8-M9-BRINGUP.md#m8-playback-and-input) | Device adapters, runtime motion and rumble integration, REV15 and runtime media integration, full services and console A/V latency |
| M9 | Synthetic B00–B13 journal and checker report the last success and first checkpoint without a successful completion, including abrupt exit and torn tail. [Boot rehearsal](M8-M9-BRINGUP.md#m9-checkpoint-journal) | Private runtime integration, actual checkpoint observations, three cold boots and save/reload |
| M15 | Three hosted scene tiers at 720p, 648p and 540p, GPU-pressure hysteresis and fixed 1080p UI dimensions. [Pacing plan](PS4-PRO-BRINGUP-PLAN.md#m15--resolution-and-pacing) | Renderer integration, presentation pacing and measured game speed |

The [M5 hosted save restart](RUNTIME-DISPATCH.md#integrated-candidate-runtime)
now reproduces the console metadata-size and hard-link failures together.
It verifies copy fallback, the previous-generation backup and both files
after a fresh launch of the integrated candidate.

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
