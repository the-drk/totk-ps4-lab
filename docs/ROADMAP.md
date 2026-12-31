# PS4 Pro milestone tracker

[Detailed plan and acceptance criteria](PS4-PRO-BRINGUP-PLAN.md) · Target 1.4.3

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

## Hosted progress toward M2–M6

The [service census](PLATFORM-SERVICE-COMPLETION.md#m2-service-inventory-for-the-ps4-pro-plan)
tracks 72 adapter gaps, with 46 observed across compiled runtime objects.
The [kernel contract](RUNTIME-DISPATCH.md#hosted-kernel) runs the pinned
scheduler with synthetic guest memory. Hardware gates remain open. The next
integration needs a real layout provider, console memory measurements and
validated platform services before attempting a private runtime link.

The pinned filesystem runtime now passes fresh-process recovery checks at five
save commit boundaries, including two-file consistency and backup preservation.
See [save recovery across process exits](RUNTIME-FS-HOST.md#save-recovery-across-process-exits).

The M5 resource contract loads bounded Zstandard frames from memory or file
slices into read-only 16 KiB images using synthetic payloads. Private resource
indexing and the console decoder build remain open.
See [bounded compressed resource loading](NATIVE-VM-CONSUMERS.md#bounded-compressed-resource-loading).

M5 also validates ELF64 RELR relocation when building native data images.
M6 runs the four draw workloads offscreen with Vulkan validation and checks
each rendered pixel. See [loader and graphics evidence](M5-M6-BRINGUP.md).

The hosted frame-policy contract now covers the M15 control logic. It starts at
1280×720, drops to 960×540 after sustained GPU-bound pressure, recovers only
after a longer healthy interval, and preserves a 1920×1080 UI surface. It is a
deterministic policy test, not a console frame-rate result.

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
