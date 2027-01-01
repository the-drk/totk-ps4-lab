# Build and test the PS4 Pro lab with Antigravity

Open the repository in Antigravity. Run the build commands in its Linux or WSL
terminal from the repository root. The artifacts below are asset-free diagnostic
and graphics probes. Game boot has its own runtime integration gates.

## M1–M7 status

| Milestone | Outside the console | PS4 Pro evidence still needed |
| --- | --- | --- |
| M1 | Basic and native diagnostics, watchdog and journal recovery checks. A separate 15-minute platform soak target repeats the mapping and thread smoke test. | Visible progress, clean exit, journal append after relaunch and a sustained 15-minute synthetic run. |
| M2 | Hosted API census, rename fault tests, probe build reports and thin-archive member hashing. Remaining production service selection and capture of the effective dependency set are open. | Actual application pools, module and process services, native rename semantics and storage durability. |
| M3 | Hosted 16 KiB reservation, permission, dirty-cache and I/O lease contracts, plus a hosted lazy thread-stack backing model for the 64 MiB console limit. Production module layout and consumer integration remain open. | Sparse backing, safe address ranges, fault routing, signal stack, handler-time protection and cleanup. |
| M4 | Hosted cooperative kernel, IPC, blocking I/O, priority inheritance and fiber/handle tests. Production scheduler and main-stack/host-service integration remain open. | Native thread/core behavior, context and TLS preservation, interruption/recovery and stress. |
| M5 | Hosted save, backup, restart, bounded Zstandard, ELF64 RELR, build-bound synthetic resource index replay with cache reclaim, a synthetic module symbol resolver, and a synthetic version and module-set identity check. Real generated layout/resource headers, real runtime symbol resolution, standalone synthetic full-runtime link and the separate private runtime link remain open. | Asset-free runtime self-test after that build exists, plus verified save/backup recovery on console storage. |
| M6 | Draw, upload/import, synchronization, headless WSI readback checks and hosted per-frame counter correlation against the presentation trace. This revision's PS4 cross-build needs the external SDK and Mesa installation below. | Draw and present EBOOTs, correct displayed colors, presentation timing, 30-minute session and memory observations. |
| M7 | Hosted Vulkan uses pinned NVN texture entry points for dirty uploads and boxed RGBA8 render-target writeback. Both hosted paths verify readback pixels and cache recovery across processes. | Validate the asset-free draw probe on PS4. Full NVN command replay, live guest invalidation, compressed target writes and runtime resource budgets still require integration. |

### Verified graphics cross-build

Antigravity reported that the asset-free draw and presentation EBOOTs from
`36abfaa` both compiled, linked, and passed OELF segment validation with
Clang 21.1.8 and the locked kit. PS4 execution and VideoOut timing remain
pending. The report's `undefined_symbols` field inventories the linked
executable's general symbol output. Use the separate
`executable_dynamic_undefined_symbols` field to inspect its dynamic table.
Antigravity reported 193 named undefined dynamic entries in each linked
executable. The counts alone do not identify which entries the targets share.
Final OELF and console loader acceptance require separate checks.

## Build in Antigravity

Use your existing Clang/LLVM 21, CMake, Ninja, Python 3, OpenOrbis, ps4-kit
sysroot and locked ps4-kit checkout. The kit commit is
`e06a0151b4cf139b4184152061d57d43a1476cd9`. For Vulkan, also supply
`glslangValidator` with SPIR-V Tools support and your built PS4 Mesa/RADV
tree. Replace the paths with absolute paths visible in the terminal.

```bash
git status --short
git rev-parse HEAD
export PS4_KIT=/absolute/path/to/ps4-kit
export OPENORBIS=/absolute/path/to/openorbis
export PS4_SYSROOT=/absolute/path/to/ps4kit-build/sysroot
python3 tools/lab.py guard
python3 tools/lab.py doctor --kit "$PS4_KIT" --require-ps4
python3 tools/lab.py fetch pc-recomp
```

For an optional Linux preflight, run
`python3 -m unittest discover -s tests -v` and `bash scripts/test-hosted.sh`.
The latter runs CPU and runtime contracts against the pinned PC reference.
[Hosted graphics setup](M5-M6-BRINGUP.md#m7-descriptor-slots-and-replay-retirement)
adds the Vulkan contracts.

Use a fresh output root for each tested revision. Capture and review the
selected toolchain manifest before building the basic and native diagnostics.
The capture command refuses to overwrite a previous manifest.

```bash
out="$PWD/build/antigravity-$(git rev-parse --short HEAD)"
mkdir -p "$out"
export TOTK_LAB_MANIFEST="$out/reviewed-toolchain.json"
python3 tools/toolchain_manifest.py capture --kit "$PS4_KIT" \
    --sdk "$OPENORBIS" --sysroot "$PS4_SYSROOT" --manifest "$TOTK_LAB_MANIFEST"
```

```bash
TOTK_LAB_BUILD="$out/readiness" TOTK_LAB_NATIVE_CANDIDATES=1 \
    bash scripts/build-readiness.sh
TOTK_LAB_BUILD="$out/rename" bash scripts/build-rename-probe.sh
TOTK_LAB_BUILD="$out/vulkan" bash scripts/build-vulkan-probe.sh \
    -DPS4_MESA_SRC=/absolute/path/to/mesa \
    -DPS4_MESA_BUILD=/absolute/path/to/mesa-build
```

Keep each `ps4-build-report.json` beside its EBOOTs. The readiness directory
also contains `readiness-checks.json` and the verified toolchain manifest.
Record the Mesa revision and local patch state separately. The selected
manifest covers the SDK, sysroot, kit and tool files listed by the checker.
The EBOOT reports record hashes and unresolved symbols for the named probes.

For a reproducible selection of graphics dependencies, inspect the Vulkan
link commands with `ninja -C "$out/vulkan" -t commands vulkan_draw_probe_eboot`
and the corresponding present target. Capture a **separate** graphics
toolchain manifest using the same `capture` command above, a fresh manifest
path, and one `--archive /absolute/path/to/library.a` per effective external
archive. The checker inventories the backing object files of selected thin
archives. Run `verify` with the same flags before and after the measured build.
Keep that manifest with the Vulkan build report.

If your existing launch method needs PKG files, these optional commands build
the basic and rename packages locally. Check that the respective title IDs
`RPLB00001` and `RPLB00002` are free on the test console before installing.
Use your existing EBOOT launch method for the separate native or Vulkan
probes. Each is in its own `<target>_eboot/eboot.bin` directory.

```bash
TOTK_LAB_BUILD="$out/readiness" TOTK_LAB_PACKAGE="$out/basic-pkg" \
    bash scripts/package-diagnostic.sh
TOTK_LAB_BUILD="$out/rename" TOTK_LAB_PACKAGE="$out/rename-pkg" \
    bash scripts/package-rename-probe.sh
```

## Run in this order on PS4 Pro

Record the firmware, launch and log retrieval method, kit/Mesa identities, lab
commit and EBOOT hashes. Keep logs and crash reports in the ignored
`private/` directory. Record each outcome before moving to the next probe.

Turn on **Settings > System > Boost Mode** before timing anything, and record
whether it was on. The lab packages do not declare Neo mode, so a PS4 Pro
otherwise runs them at base PS4 clocks. The platform probe and soak print the
measured clock as `machine cpu_mhz=`: about 1600, or about 2130 with Boost Mode.

1. **Basic diagnostic.** Run `totk_lab_diagnostic`. Check that the status screen
   advances, shows zero failures, stays visible for twenty seconds and returns
   to the shell. Copy `/data/totk-ps4-lab/diagnostic.jsonl` after each launch.
   Run the checks below. Stop here on a watchdog, hang or failed suite.
2. **Native diagnostic.** Run `totk_lab_native_diagnostic` separately. Follow the
   same two-launch procedure for `/data/totk-ps4-lab/native-diagnostic.jsonl`.
   A protection or signal failure blocks subsequent native tests. Retain the
   last completed suite and any crash record.
3. **Platform soak.** Run `totk_lab_soak_probe`. It runs for 900 seconds
   by default and prints progress roughly every ten seconds. Require
   `PASS platform soak elapsed_s=900` or later, continuing iteration counts
   and a clean exit. Record memory observations where available. If progress
   stops, capture the last line and stop using the normal test-runner controls.
4. **Rename and sync.** Run `totk_lab_rename_probe`. Copy
   `/data/totk-ps4-lab/rename-probe.log`. In package 00.04 (schema 4), require
   successful `source_size_before`, `rename_dir`, `moved_size`,
   `source_missing`, `moved_payload`, `refuse_existing`, `sync_parent_dir`, `sync_child_dir` and
   `rename_dir_durable` steps and `summary usable=1`. Record the hard-link
   result independently. The probe uses synthetic data and exercises live
   namespace and sync calls. Save recovery needs a separate runtime test.
   Schema 4 also checks `listed_size`, `file_identity_size`,
   `mapped_payload` and `whole_file_read`. The `journal_start` observation
   gives the existing log byte count before the new run.
5. **Offscreen draw.** Run `vulkan_draw_probe` and save the output. Look for
   the 100, 500, 1,000 and 2,500 draw cases, uniform snapshots, compute and
   texture readback, dirty patch and clean reuse, and fence retirement.
   Record the host-memory import result or the reported unavailable capability.
   The PS4 probe uses synthetic linear staging and serial recording. Pinned
   NVN deswizzle and worker recording are verified by the hosted tests.
6. **VideoOut presentation.** If your launcher supports arguments, first run
   `vulkan_present_probe 10` and verify color changes, steady presentation
   and a clean exit. Run `vulkan_present_probe 1800` for the measured session.
   Without arguments the PS4 probe defaults to 1,800 seconds. Retain
   `present_config`, periodic `present_second` lines, `present_correlation` and
   `present_summary`.
   Require color readbacks to pass, no acquire or present failures, and
   bounded resource use. Record observed memory at the start and end if your
   runner exposes it. File any timing outlier with the corresponding log.

```bash
python3 tools/check_diagnostic.py --single --journal private/basic-first.jsonl
python3 tools/check_diagnostic.py --before private/basic-first.jsonl \
    --journal private/basic-second.jsonl
python3 tools/check_diagnostic.py --native --single --journal private/native-first.jsonl
python3 tools/check_diagnostic.py --native --before private/native-first.jsonl \
    --journal private/native-second.jsonl
```

Save failed journal copies and the launch context before rerunning. Record
the platform soak and VideoOut runs separately. Game performance targets
need a playable build.

### First rename result

The console's 00.01 run reported `usable=0` at the combined `moved_contents`
check. Rename, occupied-destination refusal, directory sync and the return
rename each reported success. Hard linking reported errno 78 and remains
optional for this verdict.

The 00.02 rerun reported a pathname size of 8 bytes both before and after
the move. The five-byte payload matched, the source was gone, and rename
and sync calls reported success. The size discrepancy was already present
before rename. Package 00.03 measures the logical length using
`lseek(SEEK_END)` on an independently opened regular-file descriptor on
PS4. Its log also prints the `stat` and `fstat` sizes. The observation
lines can differ from the logical length. The step results and `usable`
verdict gate the test.

The 00.03 console run passed with \`summary usable=1\`. The seek-based
query returned five bytes before and after rename, and the direct read
matched the five-byte payload. Both \`stat\` and \`fstat\` still reported
eight bytes. The source lookup, occupied-destination refusal, both
directory sync calls and the return rename passed. Hard linking again
reported errno 78 and remains optional for this probe.

Package 00.04 applies the same EOF measurement to file identity, mapping
lengths, directory listing sizes and journal size accounting. The hosted
schema 4 contract injects incorrect sizes into `stat`, `fstat` and
`fstatat`, checks the exact length passed to `mmap`, verifies the bytes of
the whole-file read, and validates the starting length when the log is
opened again.

The first schema 4 console run passed with `summary usable=1`. Directory
listing, file identity, mapped payload and whole-file read all passed.
The logical size and payload were five bytes, while `stat` and `fstat`
still reported eight. The log started at byte zero, so relaunch evidence
is still needed for accounting against an existing console journal. Save
recovery and power-loss durability remain open.
