# Visible diagnostics

See the [schema 5 run guide](ANTIGRAVITY-PS4-TEST.md#schema-5-diagnostics) for the current basic and native packages.

## Original diagnostic 00.01

The user authorized local packaging and console work on 2026-12-14. Identity:
Recomp Platform Lab, `RPLB00001`, version `00.01`, content ID
`IV0001-RPLB00001_00-PLATFORMLAB00001`. The earlier proposal's label had seventeen
characters; the packaging tool rejected it, and the label is now sixteen.
This does not establish uniqueness: check installed titles before installation.

## Implemented

Original CPU-drawn 1920x1080 status screen using two linear VideoOut buffers in
slots 12/13. No Mesa/Vulkan archive or game assets. A bounded flip-completion wait
precedes reuse of the offscreen buffer; SFENCE precedes flip submission. Buffers
remain owned until shell-managed exit; no display memory is released while it
may be scanned. Display failures contribute to diagnostic failure. The screen
shows current suite, completed count, failures and journal status, and holds the
final screen for twenty seconds before kit-managed exit. A hung/aborting suite
can still prevent final results; the existing watchdog/journal identifies entry.

Fresh SDK build: `/root/totk-ps4-lab-build/readiness-screen-20261214`.
The selected 5,924-file toolchain manifest verified before and after the build;
90 original compile commands passed Jaguar flag checks, both executables passed
linked wrapper/image-guard checks, and EBOOT OELF segment checks passed.
This is selected-input provenance, not a hermetic SDK or hardware validation.

Local package: `/root/totk-ps4-lab-build/diagnostic-package-0001-verified/out/`.
`scripts/package-diagnostic.sh` creates a fresh stage, original generated icon,
and package using existing reviewed kit tools. It never uploads or deploys.
The package contains the diagnostic and toolchain runtime modules only; it is
not redistributable game content or a playable port. Keep it local, out of Git.

## Console observations and remaining acceptance

The first user-supplied console journal contains a complete basic diagnostic
run. The single-run checker passed all 11 suites with zero failures and
`journal_error=false`. The two-run checker still requires a relaunch and
an appended second complete run. The journal does not capture the final
screen or shell exit, so record those observations during the next launch.

1. Record console model/firmware and the user's existing install/launch method;
   check `RPLB00001` is not an unrelated installed title. No network scanning.
2. Transfer/install the local diagnostic through that known method, launch once.
3. Record whether splash disappears, text is readable, suite/counts update, final
   result appears for twenty seconds, and shell-managed exit returns normally.
4. Retrieve `/data/totk-ps4-lab/diagnostic.jsonl` and any kit crash output using
   the user's known retrieval method. Preserve failed runs; do not erase journals.
5. Relaunch and verify a second complete run appends a separate begin/summary.
6. Screen output is not renderer correctness. The separate 15-minute platform soak passed. Live controller and audio,
   production memory and scheduler integration and game boot remain open.

No reachable console/address or deployment method is presently established in
this session. Package validity and successful linking do not close this gate.

## Check a retrieved journal

Keep the original on the console. Put a byte-for-byte copy in the ignored
`private/` directory and run the appropriate command from the repository root.

```sh
python3 tools/check_diagnostic.py --journal private/diagnostic.jsonl
python3 tools/check_diagnostic.py --journal private/native-diagnostic.jsonl --native
```

Each command requires at least two complete runs. Use `--single` for an initial
check before relaunch. The checker reads the entire history and exits nonzero
if any run failed, stopped early or used a different suite order. For example,
`missing suite_end native_image16` means the log recorded entry without a
matching result. It does not identify the cause. Preserve earlier failures
even when later runs pass.

To verify a fresh append, save the first copy as `private/first.jsonl` and
add `--before private/first.jsonl` when checking the second copy. This rejects
an unchanged file, a rewritten prefix or a continuation of a partial run.
Record final display, successful close and shell exit separately. On Linux, both hosted executables accept
`--report PATH` for testing the same append and validation steps.

## Separate native-candidate diagnostic

`totk_lab_native_diagnostic` is a separate executable/EBOOT, not included in the
basic diagnostic PKG. It runs the native direct-pointer VM, data-image construction
and migrating-fiber/interruption contracts in one process, with visible progress,
a two-minute watchdog and checked suite-entry persistence to
`/data/totk-ps4-lab/native-diagnostic.jsonl`. VM dirty faults, native protection
changes and signal ABI assumptions make this higher risk than the basic runner.
Run the basic diagnostic first. Do not substitute this EBOOT into its package
without clearly labeling the candidate build and preserving the basic artifact.

The original three-suite build passed the SDK segment check. The expanded
nine-suite build has hosted evidence and needs its own cross-build.
Hosted repeated sanitizer execution of this composition is tracked separately
from the seventeen individual core contracts. It is not a production guest
memory system or scheduler: it makes actual native candidates runnable with
hardware-facing progress/crash attribution instead of leaving them host-only.

Set `TOTK_LAB_NATIVE_CANDIDATES=1` when running `scripts/build-readiness.sh` to
include the separate native EBOOT in selected-input provenance and linked
safeguard/import checks. At `5a940f5`, the SDK native EBOOT segment gate passed;
the expanded readiness checker also passed all three executables and 99 original
compile commands. These checks do not prove handler-time native mprotect works.

The complete opt-in readiness script now also records all three targets in the
build report, with the 5,924 selected inputs verified before and after building.
Core CI at `5a940f5` passed the individual contracts but failed to link the C++
composition because only C compiler flags enabled sanitizer runtimes. The
follow-up applies identical ASan/UBSan flags to C and C++; no checks are disabled.

At `937e859`, all seventeen individual contracts passed twenty repeats at each
of O0/O2/O3 ASan/UBSan, and the VM/fiber composition passed sixty runs:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49250290561 .
The subsequent image-suite addition passes SDK EBOOT/readiness checks (101 original
compile commands, three executables); its hosted execution is a separate gate.
This is data-image construction, not NSO parsing, relocation or loader integration.
