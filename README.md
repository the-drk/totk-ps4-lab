# TOTK PS4 Lab

An asset-free engineering workspace for assessing a native *Tears of the Kingdom*
PS4 port. **Not a playable port, emulator, or game installer.** Nothing here boots TOTK yet.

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

There is **no game runtime integration, Vulkan probe, or validated console run**.
The asset-free diagnostic now has an original CPU-rendered VideoOut status screen
and a local package script; the first PKG passed tool-level validation, not hardware
acceptance. See [console diagnostic](docs/CONSOLE-DIAGNOSTIC-RUN.md).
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
The probe uses stdout, then the kit's shell-managed exit. No persistent result
capture or onscreen UI is implemented yet; do not treat it as a console acceptance test.

For the adapter SDK compile check (existing SDK/kit only):

```bash
bash scripts/build-adapters.sh
# Optional: link/convert twelve synthetic EBOOTs, still no package/deploy.
TOTK_LAB_EBOOTS=1 bash scripts/build-adapters.sh
```

Default output: `~/totk-ps4-lab-build/adapters/`. All six upstream-API adapter
sources and separate memory experiments have cross-compiled locally; twelve
synthetic EBOOTs passed the kit's OELF segment checks.
They have not run on hardware. See [validation evidence](docs/VALIDATION.md).

The optional EBOOT build now also includes a **unified eleven-suite diagnostic**
and a bounded VM experiment. The diagnostic links pinned CPU helpers with the
adapters, records structured results and has a watchdog; it has no graphics/UI.
See [diagnostic design, commands and limitations](docs/DIAGNOSTIC.md).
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
resolves six more real filesystem imports (49 required platform definitions),
with hosted sanitizer/compiler matrices and descriptor-anchored enumeration.
This does not implement save mutations or establish console filesystem support.
The [executable pinned dispatcher slice](docs/RUNTIME-DISPATCH.md) exercises
real indirect dispatch with original native allocation/protection adapters and
synthetic functions. The baseline is 52 definitions; scheduler fixtures remain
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
