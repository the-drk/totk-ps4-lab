# Boot and correctness rehearsals

## M9 hosted boot session

Build and run from the repository root on a Linux x86-64 host.

```bash
cmake -S . -B build/session -DCMAKE_BUILD_TYPE=Release
cmake --build build/session --target boot_session_contract boot_checkpoint_contract
ctest --test-dir build/session -R '^hosted_boot_' --output-on-failure
```

The session test starts three independent processes in sequence. Each uses
fresh files. The worker writes a synthetic snapshot and exits. The parent
reopens it, restores the position and audio clock and advances one more tick.
After each launcher exits, the test driver checks the persisted bytes against
an independent expected value. All three results must agree.

| Checkpoints | Hosted operation |
| --- | --- |
| B00–B02 | Check process identity and monotonic time, reserve and commit one 16 KiB page |
| B03–B05 | Check a synthetic manifest, load a sealed image and verify two RELR-adjusted words |
| B06–B07 | Start and join a resource worker and verify its cached color value |
| B08–B09 | Check writable frame memory and draw a marker into a 64×64 CPU buffer |
| B10–B11 | Decode a logical button press and release and check the initial media clock |
| B12 | Follow a deterministic movement path for 108,000 updates with a 48 kHz clock |
| B13 | Save the final state, exit the writer, reload and advance the simulation |

The negative runs expect a wrong module checksum at B03, missing input at
B10 and either a corrupt snapshot or an occupied destination at B13.
Earlier successful checkpoints remain visible. The original journal test
also covers abrupt exit and torn records.

To retain one run, use fresh paths. The checker reports duration and memory
at every checkpoint. An unfinished checkpoint has null completion fields.
Memory counts the session structure and its mapped image and frame bytes.
It excludes allocator overhead, thread stacks, temporary objects and GPU memory.

```bash
mkdir -p private
run=$(mktemp -d private/session.XXXXXX)
build/session/boot_session_contract "$run/boot.jsonl" "$run/state" complete
python3 tools/check_boot_checkpoints.py "$run/boot.jsonl"
```

The synthetic module, CPU marker, input and accelerated clock exercise
integration plumbing. Real guest entry, the opening sequence, hardware
presentation, player control and three private cold boots remain unverified.

## M10 paired observation sheets

The simulation covers one hour of clock advancement in accelerated time.
The correctness milestone requires a separate, continuous hour of actual
play. Keep manual review sheets in a fresh private directory.

```bash
mkdir -p private
review=$(mktemp -d private/review.XXXXXX)
python3 tools/check_session.py --template reference > "$review/reference.json"
python3 tools/check_session.py --template candidate > "$review/candidate.json"
```

Use distinct non-sensitive run labels and the same route label for both
revision 1.4.3 sessions. Record consecutive elapsed whole-second intervals
from zero. End each segment where the next begins. Segments may repeat in
the same order on both runs. Duration can differ between runs. Cover all
13 scene categories, including the final save and reload check.

For each reference check, set true only when the expected behavior was
observed. For each candidate check, set true only after comparing the
corresponding behavior to the reference. Set each defect flag true if it
occurred anywhere in that interval. Leave unknowns null until reviewed.
Do not enter game files, save contents or personal information.

```bash
python3 tools/check_session.py "$review/reference.json" "$review/candidate.json"
```

Exit 0 indicates a complete self-reported comparison with no flagged issues.
Exit 1 reports failed checks, defects or less than 3,600 candidate seconds.
Exit 2 indicates malformed, incomplete or incompatible sheets. The checker
cannot establish elapsed time, source authenticity or visual correctness
independently. A synthetic journal cannot substitute for either observation
sheet. No real gameplay comparison has been recorded.
