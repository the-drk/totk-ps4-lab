# Build and test the PS4 Pro lab with Antigravity

Open the repository in Antigravity. Run the build commands in its Linux or WSL
terminal from the repository root. The artifacts below are asset-free diagnostic
and graphics probes. Game boot has its own runtime integration gates.

## M1–M8 status

| Milestone | Outside the console | PS4 Pro evidence still needed |
| --- | --- | --- |
| M1 | Basic and native diagnostics, watchdog and journal recovery checks. A separate 15-minute platform soak target repeats the mapping and thread smoke test. | The 900-second soak passed. Verify both appends, visible progress and clean exit. |
| M2 | Hosted API census, rename fault tests, probe build reports and thin-archive member hashing. Remaining production service selection and capture of the effective dependency set are open. | Rename and sync passed. Capture pools, module and process behavior, recovery and storage durability. |
| M3 | Hosted 16 KiB reservation, permission, dirty-cache and I/O lease contracts, plus a hosted lazy thread-stack backing model for the 64 MiB console limit. Production module layout and consumer integration remain open. | Sparse backing, safe address ranges, fault routing, signal stack, handler-time protection and cleanup. |
| M4 | Hosted cooperative kernel, IPC, blocking I/O, priority inheritance and fiber/handle tests. Production scheduler and main-stack/host-service integration remain open. | Native thread/core behavior, context and TLS preservation, interruption/recovery and stress. |
| M5 | Hosted save, backup, restart, bounded Zstandard, ELF64 RELR, build-bound synthetic resource index replay with cache reclaim, a synthetic module symbol resolver, and a synthetic version and module-set identity check. Real generated layout/resource headers, real runtime symbol resolution, standalone synthetic full-runtime link and the separate private runtime link remain open. | Asset-free runtime self-test after that build exists, plus verified save/backup recovery on console storage. |
| M6 | Draw, upload/import, synchronization, headless WSI readback checks and hosted per-frame counter correlation against the presentation trace. Both PS4 EBOOTs built at `eaf9294`. | Staged draw and 30-minute VideoOut results are [recorded below](#ps4-pro-30-minute-videoout-result). Timing repeatability and direct host import remain open. |
| M7 | Hosted Vulkan uses pinned NVN texture entry points for dirty uploads and boxed RGBA8 render-target writeback. Both hosted paths verify layered BC1/BC3 alias transfers, readback pixels and cache recovery across processes. | All 18 staged workloads passed on PS4. Full NVN command replay, live guest invalidation, guest-driven compressed target writes and runtime resource budgets still require integration. |
| M8 | Simulated stereo playback, motion, input, rumble, video deadlines and hosted codec checks. | Live Pad, AudioOut, REV15, VP9 playback, latency and synchronized shutdown. |

### Optional media device diagnostic

RPLB00007 uses no game inputs. From a clean checkout with a reviewed
readiness toolchain manifest and the existing kit environment, use a fresh
build and package directory. An import baseline must cover the same targets.
Keep the initial device build marked unreviewed pending import review.

```bash
set -euo pipefail
: "${TOTK_LAB_MANIFEST:?Set the path to your reviewed toolchain manifest}"
root=$(mktemp -d "$HOME/totk-ps4-lab-build/media-XXXXXX")
export TOTK_LAB_BUILD="$root/build" TOTK_LAB_PACKAGE="$root/package"
export TOTK_LAB_MEDIA_DEVICE=1
bash scripts/build-readiness.sh
bash scripts/package-diagnostic.sh media
```

Check the OELF and package locally. Run once with a signed-in controller.
During the 16-second silent test, press and release Cross several times,
move both sticks and squeeze both triggers. The result stays visible for
three seconds. Copy `/data/totk-ps4-lab/media-device.log` before relaunch.
It is replaced on each launch. Preserve the log even if the screen fails.

```bash
python3 tools/check_media_device.py /path/to/media-device.log
```

The [device check](NX2JAGUAR.md) requires a connected Cross press and
release, successful closes, 768,000 retired stereo frames and 15–18 seconds
elapsed. This tolerance is a diagnostic choice. Sticks and triggers are
observations, with bit 0 for left and bit 1 for right. The screen flag is
independent of the Pad and AudioOut verdict. Keep other pending tests separate.

### Diagnostic journals

The journal checks use only RPLB00001 and RPLB00003. The old logs
already cover single launches. Each new begin record carries the byte count
at open. The checker verifies that offset against the raw file, accepts
earlier successful records and checks the complete suite order. Keep the
journal in place between launches. Copy it in binary mode to a distinct local
filename after each exit. Use the two `--before` commands below.
Identical files cannot prove append.

The basic package keeps schema 5. Native schema 6 runs ten suites. VM, image and fiber checks run first.
Thread identity checks retirement across 64 exits. Four writers exercise 200
quiescent resets. Four dispatch readers cross 200 updates with active calls.
The texture check copies a verified 64-byte resource across two watched
16 KiB pages, rejects a mismatched alias, then verifies retry, row coverage
and busy ownership. This is a CPU cache test for linear RGBA8 views.
The playback suite uses accelerated media time and synthetic input.
The recovery suite creates a fresh `recovery-<pid>` scratch directory below
`/data/totk-ps4-lab`. It checks atomic replacement, a staged update, a
truncated primary, a checksum failure and rejection of two corrupt records.
It removes its own files on success and refuses an existing directory.
This checks reopen behavior in one process. Power loss remains untested.

The final `native_services` suite checks the executable path and module
base, processor availability, thread and process identity, 257 bytes from
the entropy provider, monotonic and wall clocks and the temporary directory.
No random bytes are logged. Expect `schema=6` in the native begin record
and ten completed suites. The checker still accepts schema 5 histories.
See the [M2 build checks](PLATFORM-SERVICE-COMPLETION.md#m2-build-checks).

Stop after a failure and retain the journal and crash output. Record the
console model, firmware, launch method, available application pools if known,
visible progress and return to the shell. The rename, platform soak and
staged draw checks already have console evidence.

### Verified graphics cross-build

Antigravity reported a clean build at
`218084076d020084a4ed9a4e6f6b5d3c207210d6` with Clang 21.1.8 and the
locked kit `e06a0151b4cf139b4184152061d57d43a1476cd9`. All 30 build steps
passed and both OELFs passed segment validation. The existing CMake warning
about missing `openorbis-pkg-config` remained. Antigravity verified these
six artifacts against its local schema 1 build report. The provenance file
was 706 bytes with SHA-256
`046ef1a821ffb91e766dcc8c5aa458e78a167b8801d0346ece1241f27d4f872e`.

| Probe | Artifact | Bytes | SHA-256 |
| --- | --- | ---: | --- |
| Draw | Executable | 25073064 | `185633937a1f38e69bb2647e5947fe17fcbae0236ab8ac0b45081c37488396b3` |
| Draw | EBOOT | 23806064 | `5e4ecff39bcc0240139ed2380d028f776afe61ec7bc53f7472c50a2e58457eb7` |
| Draw | OELF | 25458472 | `a12356836990442919db6e49775347212e834a34ccdc6052107723d46698fc9c` |
| Present | Executable | 25018832 | `3bedb89e92bb5a1e5900ac9d5983c2ab5c0589623f2a269e3b156006bd9778b4` |
| Present | EBOOT | 23756800 | `242071973cd7d554a46a6ff8fce84be06c6b3ad7c9075b786f8837db63204c83` |
| Present | OELF | 25404240 | `ab066451e72db163c5e399f8810011d17641dd7c277e09bad4441053c545d8ab` |

Each executable had 8,631 general `undefined_symbols` lines and 193 named
`executable_dynamic_undefined_symbols` entries. The dynamic count matches
the earlier `36abfaa` report. Equal counts establish neither identical
imports nor console loader acceptance. The local binaries were not uploaded.

On PS4, record the draw probe's `PASS layered Vulkan alias` lines for
8-byte and 16-byte blocks. Capture the corresponding import lines or the
explicit unsupported-extension message. Report skipped transfers separately.
The pinned NVN conversion runs only in the hosted configuration. See the later hardware results below.

### GPU block render probe at c898723

Antigravity reported that both EBOOTs built from
`c8987233629f79904f34d7966271e18df1bc48f0` with Clang 21.1.8 and the locked
kit `e06a0151b4cf139b4184152061d57d43a1476cd9`. All 31 steps passed,
including SPIR-V generation for `draw_probe_block.frag` and both OELF
segment checks. The existing `openorbis-pkg-config` warning remained.
Both executables reported 193 named dynamic undefined entries and 8,631
general undefined symbol lines.

Antigravity verified the artifact sizes and SHA-256 digests below against
its local build report. The 706-byte provenance file had SHA-256
`25a820fb052f255f7bc6c7af12864adab6a9891842d7c9bb9ba9f04b071b298e`.

| Probe | Artifact | Bytes | SHA-256 |
| --- | --- | ---: | --- |
| Draw | Executable | 25073288 | `db6199795aea00eaa7ae535d28848a928f9054f09a783d4c93cceebc0e89a456` |
| Draw | EBOOT | 23806064 | `54b82310e382670e3e6f7bec51489a5b5bf0e0ac51c28eca31d27501d128d420` |
| Draw | OELF | 25458696 | `4de17a584d28886b600d81e5c5428345bcbaef9de9b0f1ccf155471f77b1bf10` |
| Present | Executable | 25018832 | `3bedb89e92bb5a1e5900ac9d5983c2ab5c0589623f2a269e3b156006bd9778b4` |
| Present | EBOOT | 23756800 | `7e1656a03d894edacf3136b5efcce709f79f0d36e072a2ed586795f1a56e2aed` |
| Present | OELF | 25404240 | `35a361e01c93f35a177b0e84026560eb24dd471b08766e98ed6d1ecbd49a5e64` |

For PS4 execution, collect four `PASS GPU block pass` lines from the draw
probe. Expect `bytes=8` and `bytes=16` at each of `mip=0` and `mip=1`,
with layer 1, 63 checked blocks and 180 or 45 sampled pixels respectively.
Capture unsupported image usage skips or the first error verbatim. The two
NVN roundtrip markers are specific to the pinned hosted configurations.
The VideoOut probe still needs its separate 30-minute console run.

### Pipeline warmup probe at eaf9294

Antigravity reported that both EBOOTs built from
`eaf9294591ae6e910263c9914cd57b894248eae4`. All 31 steps succeeded, and
both OELFs passed segment validation. The existing CMake warning about
`openorbis-pkg-config` remained. Each linked executable reported 193
named dynamic undefined entries and 8,631 general undefined symbol lines.

Antigravity verified all six artifacts against its local asset-free
schema 1 report. The 706-byte provenance file had SHA-256
`af59dfc366a4f8f64fb42ec8d0dc6b4f95ed11181917157c2c8fc31ee46c7989`.

| Probe | Artifact | Bytes | SHA-256 |
| --- | --- | ---: | --- |
| Draw | Executable | 25073344 | `7c4633e599d30e76d1b6b16f2dba1fb5c51d76923546f45e15e2f05723dca428` |
| Draw | EBOOT | 23806064 | `88078fc735d9485faa299eff4f7a49e0016c7fc49f2cebf546541ec0856d7f9d` |
| Draw | OELF | 25458752 | `d888049fb35760c7617762f8275cf8cc4ff294127604f1f5bbac292556c147da` |
| Present | Executable | 25018832 | `3bedb89e92bb5a1e5900ac9d5983c2ab5c0589623f2a269e3b156006bd9778b4` |
| Present | EBOOT | 23756800 | `72380b76522b866767991abf4444c1773ae3b9834d01f0913110e530a1e0875c` |
| Present | OELF | 25404240 | `c8b429510bf25e684964a4bd573337d85ffa75fb372cccf65bd77111d4182b7b` |

When running this draw EBOOT on PS4, collect the warmup line and the
subsequent replay readback and fence-retirement results. Keep the four GPU
block pass results from the previous section in the same log.

```text
PASS pipeline warmup priority: rejected=1 displaced=2 required_builds=1 deferred=3
```

Console loader acceptance, draw correctness and the 30-minute VideoOut run
remain pending.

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

For graphics inventory, set `TOTK_LAB_GRAPHICS_MANIFEST="$out/graphics.json"`
in the environment of the Vulkan build command. CMake records the shader
compiler, Mesa include root and both targets’ ordered absolute archive lists
in `graphics-inputs.txt`. The script captures a missing manifest before
compilation or verifies an existing one, then verifies again afterward.
It includes kit WSI files, Vulkan and video headers, RADV, zlib and selected
thin archive objects. Keep these files private. Review the first baseline
separately. Indirect linker inputs, the host environment and unselected
media libraries still require separate review.

Use unique staging directories and check the title IDs against installed
lab packages. Both diagnostic packages default to version `00.02`. Set
`TOTK_LAB_VERSION` to a higher NN.NN value if needed.

```bash
TOTK_LAB_BUILD="$out/readiness" TOTK_LAB_PACKAGE="$out/basic-pkg" \
    bash scripts/package-diagnostic.sh basic
TOTK_LAB_BUILD="$out/readiness" TOTK_LAB_PACKAGE="$out/native-pkg" \
    bash scripts/package-diagnostic.sh native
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
   Check the saved 30-minute log with
   `python3 tools/check_videoout.py private/vulkan-present.log`.
   The checker reports frame timing, color checks and heap observations.
   Review the periodic samples for sustained memory growth and timing outliers.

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

### PS4 Pro package results and file capture

| Package | Observed console result | Evidence still needed |
| --- | --- | --- |
| RPLB00001 | Both supplied copies pass the single-run checker with 11 suites and zero failures. The copies are byte-identical and contain one run each. | An unchanged first copy followed by an appended run. |
| RPLB00002 | Both schema 4 runs report `usable=1`. The second run starts at byte 1,045. Hard link reports errno 78 on both runs. | Separate runtime save recovery and durability testing. |
| RPLB00003 | Both copies pass the single-run checker for VM, image and migrating fiber suites. The copies are byte-identical and contain one run each. | An appended run for the native diagnostic. |
| RPLB00004 | Black screen for about 15 minutes, followed by automatic closure. | Progress counters and final pass record. |
| RPLB00005 | Closed after about two seconds. | Startup stage, first reported failure if any, and final readback result. The probe renders offscreen. |
| RPLB00006 | Visible color changes during a 10-second run. | Color readback, presentation counters and a sustained 30-minute run. |

The rebuilt soak, draw and present probes mirror their output into
`/data/totk-ps4-lab/platform-soak.log`,
`/data/totk-ps4-lab/vulkan-draw.log` and
`/data/totk-ps4-lab/vulkan-present.log`. Copy each file after exit and before
relaunching because the next launch replaces it. The initial header and
startup stage can identify how far a short run got. If no file appears,
record the title ID, EBOOT hash and any console error or crash record.

For the two diagnostics, copy the journal to a fresh local filename after
each exit. Compare byte sizes after downloading. The second copy should
contain the first plus a completed run. If it has the same bytes again,
record that result and confirm the retrieval tool fetched the live
`/data/totk-ps4-lab` path.

### PS4 draw run with file capture

The PS4 Pro log identifies AMD Liverpool with RADV BONAIRE. It records
passing storage-buffer compute, staged texture sampling, both layered alias
transfers, all four GPU block passes, priority warmup and dirty-upload retry.
Descriptor replay also reaches the fence-gated reuse pass. The run stops
before the timed draw cases at the optional host import's
`vkAllocateMemory`, which returns `VK_ERROR_UNKNOWN` (-13) after the
driver advertises `VK_EXT_external_memory_host`.

The locked kit implements the underlying user-memory buffer creation as
`-ENOSYS`. The revised probe keeps the import attempt and records this
allocation rejection as a staged fallback. Host import stays unqualified
until a successful readback. The hosted failure-injection run exercises
cleanup and completion of all 18 subsequent workloads. Real device loss
and allocation exhaustion still fail the probe.
[Locked kit Mesa patch](https://github.com/the-drk/ps4-kit/blob/e06a0151b4cf139b4184152061d57d43a1476cd9/gpu/mesa-patches/0002-PS4-amdgpu-kernel-interface-over-GNM-ac_ps4_drm.c-no.patch)

Rebuild and repackage RPLB00005 only for this rerun. Copy
`/data/totk-ps4-lab/vulkan-draw.log` and check for
`fallback=staged`, the 100/500/1,000/2,500 workload groups and
`PASS offscreen Vulkan draw and readback`. The soak and VideoOut packages
with file capture can still be tested separately.

### PS4 staged draw and 15-minute soak passed

The follow-up draw log completed all 18 workloads and finished with
`PASS offscreen Vulkan draw and readback`. It includes BC1 and BC3 block
passes at both mip levels, layered alias readback, priority warmup, upload
retry and fence retirement. The host import returned -13 at 4,096-byte
alignment with a 16,384-byte allocation and memory type 5. The probe logged
`fallback=staged` and continued.

```bash
python3 tools/check_m7_replay.py --ps4 --allow-import-rejection private/vulkan-draw.log
```

The platform soak reported 2,085 MHz and logged 89 progress checkpoints
before `PASS platform soak elapsed_s=900 iterations=8911`. The staged
draw and basic platform soak checks have PS4 evidence. Direct host import
remains open. The subsequent VideoOut result follows below.

### PS4 Pro 30-minute VideoOut result

The console log passed the duration, flip, color readback and completion
checks. It recorded 1,800.007 seconds at 1920 × 1080, with 104,938 frames
and flips, six color checks and zero mismatches. Acquire timeouts and
suboptimal acquire or present results were all zero. The reported heap
started at 0 MiB, reached 1 MiB by the first sample and stayed at 1 MiB
through the final sample. The heap number covers the probe's reported
allocator telemetry.

The median, p95 and p99 frame intervals were 16.68, 16.70 and 16.72 ms.
The full-run average was 58.30 FPS. Of 175 reporting windows, 173 showed
59.9 FPS, the first showed 60.1 FPS and one showed 7.8 FPS. All three frame
gaps above 25 ms were classified as wait-bound. The worst gap was
49,220.61 ms with 49,220.41 ms attributed to wait counters. Between
1,271.3 and 1,327.8 seconds the log shows a 56.5-second reporting interval
and elevated acquire time. Regular timing resumed afterward. The log
does not identify the trigger for the pause.

M6 now has a completed on-console VideoOut run and readback evidence.
Timing repeatability remains open until the long pause is explained or
characterized in a repeat run. Direct host-memory import also remains open.

### VideoOut phase trace

The next RPLB00006 build advertises `phase_trace=1`. Keep the complete
`vulkan-present.log` after exit. Run
`python3 tools/check_videoout.py private/vulkan-present.log` on the copy.
Earlier logs still work, but lack the individual phase measurements.

The probe retains the eight longest intervals between consecutive returns
from presentation, ordered longest first. It writes `present_gap` records
after draining the queue. Each includes the one-based frame number and end
time since startup. The checker verifies the phase totals, maximum interval
and long-gap counts. The maximum covers the entire run. Percentiles use the
first 262,144 intervals at most.

For a pause, compare fence wait, slot retirement (timestamp queries, readback
and fence reset), image acquisition, command recording, submission and
presentation. The remainder in `other_ns` includes time between calls and
periodic reporting. These are elapsed CPU clock readings. A process suspension
can inflate any phase. Record any console menu or focus changes and their
approximate time during the next run.

In a hosted three-second validation run, suspending the probe for 300 ms
produced a 313.59 ms gap with 312.97 ms inside presentation. The hosted
CTest checks the mirrored log on each normal run without injecting a pause.
The earlier PS4 gap still needs independent evidence.
