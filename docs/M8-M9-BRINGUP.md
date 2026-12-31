# M8 media rehearsal and M9 boot checkpoints

## M8 playback and input

The hosted session models a two-buffer audio queue at 48 kHz. Only an
in-order completion of a submitted buffer advances the sample clock.
Duplicate and old-session completions are ignored. An empty-device tick
records an underrun without advancing video. Pause blocks new submissions
and video presentation while allowing already submitted audio to retire.
The pad state translates logical button edges, normalizes sticks with a
deadzone, carries trigger values and releases held input on disconnect.
The deterministic fixture advances two minutes of simulated media time
with a controller disconnect and reconnect.

The optional FFmpeg fixture generates silent 48 kHz stereo Opus and a VP9
test pattern, then drives the same playback clock from decoded sample counts
and frame timestamps. It checks all 57 frames arrive within one audio
buffer of their scheduled sample position and that 96,000 decoded samples
per channel retire. CI exercises this path without a display or sound device.
PS4 Pad and AudioOut integration, motion, vibration, REV15 behavior, real
latency measurements and production decoder linkage remain open.

```bash
cmake -S . -B build/media -DTOTK_LAB_HOST_MEDIA_CODECS=ON
cmake --build build/media --target media_session_contract boot_checkpoint_contract
ctest --test-dir build/media -R '^hosted_(media_(session|codec)|boot_checkpoint)_contract$' --output-on-failure
```

The codec lane needs FFmpeg and FFprobe with Opus and VP9 enabled.

## M9 checkpoint journal

The asset-free writer creates one new file per launch and flushes entry and
completion records for each checkpoint from B00 through B13. Each record
carries monotonic elapsed nanoseconds and a caller-supplied byte count.
The hosted test covers a complete sequence, an abrupt process exit after
the B08 entry, and a B05 failure. It checks that a torn last line preserves
the earlier evidence and that a malformed complete line is rejected.

```bash
mkdir -p private
build/media/boot_checkpoint_contract private/rehearsal-01.jsonl interrupt
python3 tools/check_boot_checkpoints.py private/rehearsal-01.jsonl
```

The interruption fixture exits with status 23. The checker reports
`last_success=B07` and `first_without_success=B08` in its JSON output.
Exit status 0 means the rehearsal completed, 1 means it stopped or failed,
and 2 means the journal could not be read or validated. Keep one file per run.
The writer labels these records `synthetic`. Connecting actual checkpoint
producers depends on the private runtime link and its M5, M7 and M8 prerequisites.
