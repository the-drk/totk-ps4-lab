# TOTK PS4 Lab

An asset-free engineering workspace for assessing a native *Tears of the Kingdom*
PS4 port. **Not a playable port, emulator, or game installer.** Nothing here boots TOTK yet.

**[PS4 Pro bring-up plan](docs/PS4-PRO-BRINGUP-PLAN.md)** · [Milestone tracker](docs/ROADMAP.md) · [Antigravity build and PS4 test guide](docs/ANTIGRAVITY-PS4-TEST.md)

Target version 1.4.3 with 30 FPS in normal play and 20 FPS in demanding
scenes. The planned scene resolution ranges from 720p to 540p with a 1080p UI.
These are targets pending hardware measurements.

## Decision

Use **ps4-kit for the platform**, the **existing TOTK PS4 port as a hardware/reference
baseline**, and evaluate the **available PC recomp as the game-code foundation**.
The old PS4 port's original recompiler URL returns 404, but an exact-commit public
backup was recovered on 2026-12-13 and the TOTK patch applies cleanly. This isolated
reference does not replace the validated PC-runtime track or establish game boot.
See [legacy recovery](docs/LEGACY-RECOVERY.md), [the assessment](docs/ASSESSMENT.md),
[integration boundaries](docs/ARCHITECTURE.md), and [milestones](docs/ROADMAP.md).

## What works in this repository

- Pinned, optional read-only reference fetching, without executing upstream scripts.
- Toolchain diagnostics and build-provenance recording, including dirty-kit detection.
- A small original CPU/memory/thread probe, built natively or through ps4-kit to EBOOT.
- Asset-free unit tests, CI, and a tracked-path guard against common private/game outputs.
- Eleven-suite diagnostic with a native CPU-rendered status screen, persistent
  journal, watchdog and shell-managed exit; a local diagnostic PKG validates.
- Explicit direct-pointer 16 KiB VM candidates, dirty tracking, task epochs,
  native file-read integration and migratable fibers/interruption candidates.
- [Watched data images and async file reads](docs/NATIVE-VM-CONSUMERS.md#watched-images-and-cache-invalidation)
  with retryable 4 KiB cache invalidations under a task epoch.
- [Pinned filesystem calls on watched guest memory](docs/RUNTIME-FS-HOST.md#watched-guest-file-io).
  The hosted contract exercises real save-file reads and writes through the
  dispatcher and host registry using a synthetic profile.
- [Native dispatch updates across fiber migration](docs/RUNTIME-DISPATCH.md#native-16-kib-rerouting).
  A hosted guest call moves between workers while dispatch updates wait,
  then reads back a temporary file into watched memory.
- [Hosted kernel scheduling](docs/RUNTIME-DISPATCH.md#hosted-kernel) exercises
  38 synthetic guest threads, priority handoff and fiber exit through the
  pinned scheduler, host registry and dispatcher.

### Latest verified checkpoints

| Area | Evidence | What it does not establish |
| --- | --- | --- |
| Core candidates at `937e859` | [17 contracts × 20 repeats × O0/O2/O3 ASan/UBSan, plus 60 composed VM/fiber runs](https://github.com/the-drk/totk-ps4-lab/actions/runs/49250290561) (subsequent local additions expand to 21 core contracts, 6 TSan contracts including fiber/dispatch/patch16/async-IO16) | Production scheduler, console signal ABI or game boot |
| Platform services | 98/165 external APIs defined (latest hosted [13-contract matrix](https://github.com/the-drk/totk-ps4-lab/actions/runs/49244001743) ran at 91/165; local `fs_host.c` + `hostfn.c` + `dispatch.c`, unsynced-rename candidate, uptime/random/locale/stderr-path pass) | Complete platform implementation or full runtime link |
| Visible diagnostic | SDK link/EBOOT checks, selected 5,924-file toolchain manifest verified before/after, local PKG hash/signature validation | Successful installation, visible output or correctness on hardware |

### Boot-critical work still open

1. Run the visible asset-free diagnostic on the console; record exit/relaunch and
   retrieve its journal. Console model/firmware and transfer method are still needed.
2. Extend direct-pointer guest memory and dirty tracking beyond the hosted
   filesystem calls. Integrate the scheduler and interruption candidates.
3. Close generated-header/dependency provenance and full executable link gates.
4. Connect and validate graphics/shader translation, audio and controller input.
5. Only then attempt private game boot using user-authorized, locally held inputs.

No console FPS, fifteen-minute hardware session, game boot or delivery date is claimed.

The separate `totk_lab_native_diagnostic` EBOOT composes direct-pointer VM,
data-image construction and migrating-fiber/interruption checks with display,
watchdog and a distinct journal. Image construction validates copy/zero-fill,
permission sealing and collision refusal; it does not parse or relocate NSOs.
The opt-in SDK readiness path checks all three executables and 101 original
compile commands against Jaguar flags and linked safeguards. Enable it with
`TOTK_LAB_NATIVE_CANDIDATES=1`; this does not change the basic package contents.
It is **not** in the first/basic PKG; run the basic diagnostic before testing
fault-handling candidates. See [hardware run order](docs/CONSOLE-DIAGNOSTIC-RUN.md).

The asset-free diagnostic has an original CPU-rendered VideoOut status screen
and a local package script. The [Vulkan probes](docs/M5-M6-BRINGUP.md) cover
hosted draw and presentation checks. Console execution and game runtime
integration remain open. See [console diagnostic](docs/CONSOLE-DIAGNOSTIC-RUN.md).
The path guard is a safety net, not a complete content or license scanner.

## Start in WSL

For ongoing development, prefer [hosted bring-up](docs/HOSTED-BRINGUP.md):
GitHub Actions runs the pinned runtime's synthetic CPU checks and the initial
platform-contract tests without an SDK or game files. Local builds below remain
optional; no heavy local rebuild is required for those CI checks.

```bash
cd /mnt/c/Users/drk/Desktop/cli-node-windows-x64/totk-ps4-lab
python3 -m unittest discover -s tests -v
python3 tools/lab.py guard
python3 tools/lab.py doctor --kit /root/ps4-kit --require-ps4

# Original probe only; needs no game or SDK on the host path.
cmake -S . -B build/host -G Ninja -DCMAKE_CXX_COMPILER=clang++-21
cmake --build build/host
ctest --test-dir build/host --output-on-failure

# PS4 cross-build; writes outside the source tree and does NOT upload or package.
PS4_KIT=/root/ps4-kit bash scripts/build-probe.sh
```

Default cross-build output: `~/totk-ps4-lab-build/probe/`:
`totk_lab_probe`, `totk_lab_probe_eboot/eboot.bin`, OELF and `provenance.json`.
The small probe uses stdout, then the kit's shell-managed exit. For a visible
screen and persistent results, use the separate diagnostic described below.

For the adapter SDK compile check (existing SDK/kit only):

```bash
bash scripts/build-adapters.sh
# Optional: link/convert synthetic EBOOTs, still no package/deploy.
TOTK_LAB_EBOOTS=1 bash scripts/build-adapters.sh
```

Default output: `~/totk-ps4-lab-build/adapters/`. Current production adapters and
separate memory experiments have cross-compiled locally. Synthetic EBOOT segment
checks and selected-input readiness builds are documented separately.
They have not run on hardware. See [validation evidence](docs/VALIDATION.md).

The optional EBOOT build now also includes a **unified eleven-suite diagnostic**
and a bounded VM experiment. The diagnostic links pinned CPU helpers with the
adapters, records structured results and has a watchdog. Its PS4 build now has a
CPU-rendered VideoOut screen; this is not a Vulkan renderer or game UI.
See [current console diagnostic](docs/CONSOLE-DIAGNOSTIC-RUN.md) and the earlier
[diagnostic design](docs/DIAGNOSTIC.md).

For local diagnostic packaging with the already provisioned, reviewed toolchain:

```bash
TOTK_LAB_MANIFEST="$PWD/private/toolchain-20261213.json" \
  TOTK_LAB_BUILD="$HOME/totk-ps4-lab-build/readiness-screen" \
  bash scripts/build-readiness.sh
TOTK_LAB_BUILD="$HOME/totk-ps4-lab-build/readiness-screen" \
  TOTK_LAB_PACKAGE="$HOME/totk-ps4-lab-build/diagnostic-package-new" \
  bash scripts/package-diagnostic.sh
```

Use your reviewed manifest, not an unverified replacement. Packaging refuses an
existing output directory and never installs/uploads/deploys. Packages and SDK
modules remain local and out of Git. Identity: **Recomp Platform Lab**, `RPLB00001`,
`00.01`; check installed-title conflicts before installation.
Thread ownership/timed joins and instrumented 4 KiB memory permissions are
described in [lifecycle and memory bring-up](docs/LIFECYCLE-AND-MEMORY.md).
Instrumented dirty-page snapshots and generation-based exclusive operations are
described in [memory tracking](docs/MEMORY-TRACKING.md); these do not replace
the runtime's direct-pointer VM or native CPU helpers.
Read-only metadata, bounded whole-file reads and the staged file-to-checked-memory
bridge are documented in [file streaming](docs/FILE-STREAMING.md). The bridge is
not a game filesystem or direct-pointer pager.
Bounded asynchronous request ownership, atomic scatter commits, native recursive
locks and hosted compiler/optimization stress are documented in
[asynchronous I/O and locks](docs/ASYNC-IO-AND-LOCKS.md). The real pinned runtime's
[object/link gap](docs/RUNTIME-LINK-GAP.md) is now audited in Actions without
fabricating missing generated headers or unsupported platform services.
The later [read-only filesystem query backend](docs/FILESYSTEM-QUERIES.md)
provides descriptor-anchored enumeration and metadata queries,
with hosted sanitizer/compiler matrices and descriptor-anchored enumeration.
Later [platform services](docs/PLATFORM-SERVICE-COMPLETION.md) add atomic writes,
replacement, append streams and file mappings; none establish console durability.
The [executable pinned dispatcher slice](docs/RUNTIME-DISPATCH.md) exercises
real indirect dispatch with original native allocation/protection adapters and
synthetic functions. Scheduler fixtures remain
test-only, and this is not a full runtime or game boot.
The [real host-call integration](docs/RUNTIME-HOST-CALLS.md) extends that slice
to the unmodified host registry, nested calls and observer/original routing.

For the complete Jaguar-targeted contract suite, use a capable Linux host and
existing Clang/CMake/Ninja plus the pinned reference:

```bash
bash scripts/test-hosted.sh
```

The script checks advertised CPU capabilities before building or executing and
does not fetch/install anything. The local AMD A4-3330MX lacks AVX and cannot
reliably execute `-march=btver2` binaries; observed SIGILL at `vstmxcsr` confirms
that mismatch. Cross-compilation remains valid, but passing selected tests on
that host does not validate the Jaguar instruction paths. Do not remove target
features to label the console-target suite green. Hosted Actions run the intended
target with sanitizers on capable runners.

Optional reference checkouts, ignored by Git:

```bash
python3 tools/lab.py fetch ps4-port
python3 tools/lab.py fetch pc-recomp
python3 tools/lab.py fetch android
```

Existing checkouts are never reset or overwritten. A partial/failed fetch is left
in place for inspection, not automatically deleted. An existing kit can be used
externally; it does not need to be copied or fetched into this repository.

## Game and licensing boundary

Use only game data you are authorized to access. No keys, game files, extracted
modules, generated game C/C++, shaders, saves, or game-containing packages belong
in Git or CI artifacts. This workspace does not obtain or extract games.
Keep private data outside the repository or under ignored `private/` and
`generated/`. Review staged files manually as well as running the guard.

The scaffold is MIT; external projects retain their own licenses. See
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). No Nintendo affiliation.
