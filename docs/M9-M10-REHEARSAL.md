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

## Pinned kernel session recovery

The integrated candidates now run a synthetic session inside the guest main
thread under the pinned scheduler. Both use the [hosted kernel build](RUNTIME-DISPATCH.md#hosted-kernel).
Run these tests after building both integrated candidates.

```sh
ctest --test-dir build/dispatch -R '^upstream_runtime_kernel16_integrated.*_session$' --output-on-failure
```

Three independent launches advance 36,000 updates each at a simulated
30 Hz. Each launch decodes pad reports, advances a 64×64 visit map and
paces updates at 1,600 stereo frames each. A segment sends 240,000 silent
blocks of 240 frames through the same adapter as the device diagnostic.
The simulated sink retires 225,000 buffers of 256 frames and drains before
saving. The checker requires a maximum deadline delay of 192 samples and
no additional output during the final read-only launch. The relocated
module byte selects the direction change interval. A held button spans
the first restart. Treating it as a new press would shift the subsequent
path by one row.

Each launch saves through the guest filesystem, commits, remounts and reads
back the new generation. The next process discovers the last contiguous
generation and continues from its saved state. A fourth launch verifies
the finished session without another commit. An independent Python model
calculates the path from absolute tick numbers and compares every byte of
the map, cursor, button state, counters and checksum across both module
variants. Truncated, corrupt, out-of-bounds, misnumbered and missing
snapshots must fail without creating a new generation.

The serialized candidate also runs with incorrect file sizes and unavailable
hard links. The supervisor terminates the second segment via the existing
publication fault hooks. Before the rename, restart must replay segment two.
After the rename, restart must advance directly to segment three. Both paths
must converge on the same 108,000 updates and 172,800,000 stereo frames,
with no pending transaction.

These are accelerated host tests with synthetic reports and simulated PCM
retirement. They measure neither real-time playback nor frame rate. Hardware
input, audio, graphics, power-loss recovery and private boot remain open.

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
