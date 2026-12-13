# Milestones and acceptance gates

## M0 — Reproducible platform scaffold (started)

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

## M1 — Hardware correctness, no game files

Run kit-test first rather than duplicating its complete Vulkan suite. Establish
known-color presentation and readback, audio tone, controller input, allocation
budgets and exit/relaunch. Then add targeted 16 KiB page-boundary and alias tests,
mutex/condition-variable progress tests, and the exact ISA features required by
the lifted runtime. No unsafe fault probes or huge fixed mappings on the main app
until their teardown and conflict behavior are reviewed.

Gate: repeatable 15-minute synthetic session, bounded allocations, correct pixels,
working audio/input, no kernel/driver errors and correct relaunch.

## M2 — Select and adapt the game foundation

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

Current partial evidence: hosted Actions compile five real pinned runtime objects
and relocatably link them together and with the original adapters. Three more
units stop at real generated-header boundaries. This is not item 4 complete: no
runtime executable or backend VM/fiber/interruption implementation exists.
Two selected units (dispatcher and host registry) now execute together under
hosted synthetic contracts. This does not close the full runtime/console gate.
Laboratory async I/O, atomic scatter commits and recursive/blocking-once tests
reduce isolated integration risks but do not replace the guest scheduler.

Gate: unit/selftests passing, documented memory budget and error paths; unsupported
services fail visibly rather than returning fabricated success.

## M3 — Private boot and correct baseline

After M2, use one authorized, version-verified dump locally. Boot title screen,
opening movie and one fixed save/scene. Validate save integrity, lighting,
shadows, water, CPU/GPU synchronization and stable audio. Keep original Switch
timing initially; do not hide slowness behind frame generation.

## M4 — Optimize measured bottlenecks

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
