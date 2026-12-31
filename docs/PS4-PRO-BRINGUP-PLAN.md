# TOTK PS4 Pro bring-up plan

**Target** • PS4 Pro, version 1.4.3 (`v143`), native Jaguar build. Aim for
30 FPS in normal play and 20 FPS in demanding scenes, with correct game speed.
Start at 1280×720 internally, permit 960×540 under GPU pressure and keep the UI
at the 1920×1080 output resolution. No PS4 gameplay or FPS has been demonstrated.

[Milestone tracker](ROADMAP.md) · [Architecture](ARCHITECTURE.md) ·
[Hardware run order](CONSOLE-DIAGNOSTIC-RUN.md) · [Source lock](../sources.lock.json)

## Baseline and ownership

At [d3797bc](https://github.com/the-drk/totk-ps4-lab/commit/d3797bc1576c841a1394a0d2e4ab3150325787c3)
all ten triggered workflows passed. Local checks covered 88 CTest cases and
70 Python tests. The adapter baseline required 93 of 165 external definitions.
The [dispatcher matrix](https://github.com/the-drk/totk-ps4-lab/actions/runs/52820385072)
exercises a migrating synthetic guest call, watched file transfers and coordinated
16 KiB table updates. The [runtime audit](https://github.com/the-drk/totk-ps4-lab/actions/runs/52820385093)
tracks unresolved imports. The basic diagnostic has earlier EBOOT and package
validation. None of this proves console execution.

Use the pinned PC runtime for guest semantics, static recompilation, NVN and
host services. ps4-kit owns startup, wrappers, crash infrastructure, presentation
and shell exit. The adapter owns Orbis integration. Use the recovered PS4 port
as a comparator. Preserve the source lock and read-only references. Make runtime
adaptations in a separate integration workspace and retain licenses. Keep Jaguar
`btver2`, no AVX2/FMA, and detect Pro capabilities before enabling a Pro profile.

Require explicit `v143` selection wherever a tool otherwise defaults to `v121`.
Use only authorized private inputs. Keep modules, generated game source, shaders,
private configuration, user data, saves, SDK files and packages out of Git and CI.
Publish original code, tests, build instructions and sanitized results only.

## Work order and completion evidence

M0 precedes everything. Run M1 and M2 concurrently. Develop hosted M3–M5
contracts while waiting for hardware. Start M6 as soon as the platform is ready
and work on M8 alongside M7. Instrument each subsystem from its first test.
M9 requires M5, M7 and M8. Establish correctness before enabling optimizations.

### M0 — Baseline and tracking

Publish this plan, update architecture and link the tracker from the README.
Record the exact commit and reference identities, test totals and hardware
status separately. Push verified changes to main and inspect every triggered
workflow. Preserve failures alongside later passing results.

### M1 — First hardware evidence

Record console model, firmware, launch method, package identity conflicts,
available application pools and the journal retrieval path. Use the existing
basic diagnostic first. Check visible progress, watchdog, saved results and
return to the shell. Retrieve a journal, relaunch and verify an appended second
complete run using `tools/check_diagnostic.py --before` with the first copy.
Repeat for the separately labeled native diagnostic with `--native`. Require
15 minutes of sustained synthetic operation with no hang, corruption or
unexplained memory growth. Retain crash records. Stop on failed protection or
signal checks before attempting more complex workloads.

### M2 — Services and build provenance

Refresh API coverage, object audit and full runtime census. Classify every
unresolved import by consumer and requirement. Complete required thread,
timing, process, module and storage services. Exclude optional desktop paths
explicitly. Verify atomic no-replace rename, replacement durability, directory
sync and recovery on console. An unsupported operation must return an error.
Pin effective compiler, sysroot, SDK, kit, Vulkan headers, Mesa/RADV, VMA,
Opus, libvpx and Zstandard inputs, including object files backing thin archives.
Require clean selection of one implementation per symbol, no unexpected imports,
Jaguar instruction checks, wrapper and image guards and valid EBOOT segments.

### M3 — Native memory (M1, M2)

Verify collision-safe fixed reservations below 2^39 and measure actual backing
of sparse reservations. Plan each module, stack, kernel, TLS, heap and alias
span before mutation. Keep guest-visible 4 KiB semantics separate from 16 KiB
host protections. Refuse mixed incompatible permissions or unowned holes.
Test decommit, zero-on-recommit, ordinary stores, atomic and cross-page SIMD
access, alternate-stack ownership and handler-time protection changes on PS4.
Hold task leases through I/O completion and every pointer access. Drain dirty
pages under quiescence, invalidate all four logical cache units per native page
and retain rejected batches. Require bounded memory use and repeatable cleanup.

### M4 — Kernel and scheduler (M2, M3)

Link the pinned kernel with real host registration and dispatch. Start with
cooperative checkpoints. Exercise guest thread creation, start, waits, priority
and core masks, event signals, cancellation, timeout, lock handoff and exit.
Ensure blocking host operations return virtual cores and suspended tasks can
resume through a closed dispatch admission gate. Cover nonlocal exits and
handle retirement. Check CPU state, TLS, floating-point registers and native
identity after migration. Enable asynchronous interruption only after proving
ownership, context safety and recovery around host calls and assembly switches.
Require bounded stress with no lost wakes, deadlocks, unexplained starvation or
leaked leases. Keep aggressive affinity and preemption experimental.

### M5 — Loader, storage and whole-runtime link (M3, M4)

Validate version and input identity before consuming generated layout and
RomFS configuration. Account for the v143 module set, RELR relocations, symbol
resolution and compressed resources. Never supply invented production headers.
Connect remaining file variants, streaming, bounded decompression, transactional
saves, backup recovery, IPC and shutdown. Build an asset-free runtime self-test
with explicit synthetic module inputs. Require a clean standalone link, then
repeat the self-test on hardware. Keep the real private link a separate gate.

### M6 — Graphics feasibility (M1, M2)

Bring up kit WSI, RADV, VideoOut and device capability reports. Test required
formats, descriptor limits, host-memory imports, barriers, fences, semaphores,
compute, depth and blending. Compare original geometry and known-color readbacks
against an oracle. Benchmark 100, 500, 1,000 and 2,500 draws per frame with
changing uniforms. Separate recording, submission, GPU and presentation times.
Never drop synchronization based on assumptions from the legacy backend.
Require 30 minutes of correct presentation, bounded memory and repeatable timings.

### M7 — NVN replay (M3, M6)

Integrate sequential replay, texture layout and conversion, render targets,
descriptor state, uniform snapshots, cache invalidation and resource retirement.
Compare supported direct sharing with bounded staging. Reject configurations
whose shadow copies exceed measured memory. Validate version-matched host shader
preparation and SPIR-V, key caches by build and driver, and bound pipeline warmup.
Require representative synthetic scenes with correct readbacks, no unexplained
skipped draws and no reuse before GPU completion. Defer overlapping work until
its hazards are tested.

### M8 — Input, audio, video and services (M2, M4)

Map DualShock 4 buttons, triggers, sticks, motion, calibration and vibration.
Verify disconnect, reconnect and latency. Exercise REV15 audio, 48 kHz stereo,
Opus, buffer completion, pause and underrun recovery. Pace VP9 playback from its
media clock. Validate UI text, user profile, storage, lifecycle and required IPC.
Require synchronized synthetic video and audio with live input throughout an
extended session and clean shutdown.

### M9 — Private boot checkpoints (M5, M7, M8)

Journal entry, completion, time and memory at every checkpoint. Preserve the
first missing completion, last successful checkpoint and crash evidence.

| ID | Required observation | ID | Required observation |
|---|---|---|---|
| B00 | App launches | B07 | Resource reads succeed |
| B01 | Platform initialized | B08 | Graphics initialized |
| B02 | Memory reserved | B09 | First valid rendered frame |
| B03 | Version and modules verified | B10 | Title accepts input |
| B04 | Load and relocation complete | B11 | Opening sequence completes |
| B05 | Guest entry reached | B12 | Controllable world |
| B06 | Scheduler and services ready | B13 | Save, exit and reload |

Require three consecutive cold boots to player control and successful persistence.
Keep originals backed up and use a disposable profile during development.

### M10 — Correctness baseline (M9)

Compare with the same revision on a legitimate reference run. Exercise traversal,
settlements and NPCs, the Depths, shrines, weather, combat, building and fusion,
inventory, map, fast travel and save reload. Check shadows, water, lighting,
physics, collisions, dialogue and cutscenes. Require a 60-minute session with no
major visual defect, invalid save or progression blocker.

## Performance program

### M11 — Instrument and establish the critical path

Use a bounded frame ring with monotonic timestamps. Capture guest and worker
time, scheduling waits, replay, driver submission, GPU time, present waits,
shaders, cache misses, uploads, streaming, pool peaks, audio underruns and
input latency. Record the console, firmware, build hashes, settings, route,
cache state and internal resolution. Benchmark repeatable game-time routes with
fixed starting states. Compare warm runs in ABBA and BAAB order. Record cold
startup separately. Tie every slow-frame class to a measured dependency.

The [legacy assessment](ASSESSMENT.md) reports 80–190 ms of replay, 35–70 ms
of logic in slow frames and about 10 ms of GPU activity. Those measurements
come from another build. For normal scenes aim for replay ≤25 ms, guest work
≤28 ms and GPU work ≤28 ms. Overlapping costs cannot be added to predict FPS.
The full frame must still fit 33.33 ms, or 50 ms for heavy scenes.

### M12–M14 — Optimize independently after M10 and M11

- **M12 CPU and scheduler.** Profile lifted hotspots, spills, dispatch, waits
  and contention. Evaluate register caching, verified SIMD lowering, worker
  placement and private PGO behind switches. Retain differential CPU and timing
  tests. Require measured improvement without changing guest semantics.
- **M13 Replay.** Reduce redundant binds, state validation, uniform copies,
  texture uploads and command allocation. Test prewarmed pipelines, bounded
  asynchronous replay and ordered parallel recording separately. Compare
  readbacks, skipped draws and synchronization on each change. Target ≤42 ms
  replay in heavy scenes. If Vulkan remains the blocker, review a lower-overhead
  backend separately while retaining the correct Vulkan path.
- **M14 Memory.** Budget direct and flexible pools independently for code,
  guest memory, stacks, graphics, textures, pipelines, media, staging and I/O.
  Reserve 10% measured headroom per constrained pool. Use bounded eviction
  and reuse. Test compression or lazy mapping separately only if needed.
  Require stable peaks over repeated traversal and 50 fast-travel cycles.

### M15 — Resolution and pacing

Use 1280×720, 1152×648 and 960×540 scene tiers with a separate 1920×1080 UI.
Start at 720p. Step down only under sustained GPU pressure, with a longer
recovery interval before stepping up. Keep CPU-bound frames visible in traces.
Prefer two refresh periods at 60 Hz in normal scenes and allow three in
preclassified heavy scenes. Preserve real-time physics, animation and audio.
Disable frame generation and exclude repeated images from frame counts.

The hosted controller steps one tier at a time after eight consecutive
GPU-bound frames above the 30 FPS budget. Recovery requires 45 consecutive
frames at or below 28 ms. A slow CPU-bound frame resets the recovery streak.
The hosted `frame_policy_contract` exercises the resolution controller's
hysteresis and UI invariant. It does not authorize enabling the controller in
the renderer until GPU timestamps and presentation behavior are measured on
the target platform.

### M16 — Performance qualification

Run every route three times for ten minutes on the same PS4 Pro. Report each
run separately with average FPS, 1% low, p50/p95/p99 intervals, memory peaks,
tier residency, game speed and defects. Use measured refresh periods with 0.5 ms
timestamp tolerance. Report loading and movies separately.

| Class | Routes | Average per run | p95 interval |
|---|---|---:|---:|
| Normal | Great Sky Island, outdoor exploration, interiors, shrines, inventory/map, moderate settlements | ≥29.5 FPS | ≤2 refresh periods + tolerance |
| Heavy | Dense settlements, combat, weather, physics constructions, demanding Depths scenes | ≥19.8 FPS | ≤3 refresh periods + tolerance |

No ten-second gameplay window below 19.5 FPS. Require simulation speed within
1% of real time, no missing effects and no intentional draw skipping. Publish
the measured shortfall if a gate fails. Never infer PS4 FPS from hosted timings.

### M17 — Stability and progression

Require a four-hour session, ten cold boots, 50 save/load cycles and 50 fast
travels. Exercise controller loss, interrupted saves and recovery on disposable
profiles. Check memory after transitions. Complete a main-story playthrough
with defect records. Require zero reproducible crashes, save corruption,
memory exhaustion or unresolved campaign blockers in qualification.

### M18 — Private build and rollback

Freeze source and dependency revisions. Verify provenance, linked safeguards,
package identity, startup, upgrade, save preservation, uninstall/reinstall and
rollback with backups. Separate diagnostic and gameplay configurations. Retain
bounded logging and a known-good build. Record build hashes, compatibility,
benchmark evidence and remaining limitations. No automatic deployment or
public game package distribution.

## Evidence and next work

Every milestone records revision, enabled features, checks, hardware evidence,
blockers and the next independent step. Re-run the Python suite, tracked-path
guard and affected hosted contracts before pushing. Keep hardware gates open
until PS4 Pro evidence exists. Start with the service census and pinned kernel
contract, then VM consumers, graphics feasibility and save durability.
