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
The [standalone Pad and AudioOut diagnostic](NX2JAGUAR.md) adds the PS4
device path and a hosted failure suite. Console validation, runtime device
integration, motion, vibration, REV15 behavior, real
latency measurements and production decoder linkage remain open.

```bash
cmake -S . -B build/media -DTOTK_LAB_HOST_MEDIA_CODECS=ON
cmake --build build/media --target media_session_contract boot_checkpoint_contract
ctest --test-dir build/media -R '^hosted_(media_(session|codec)|boot_checkpoint)_contract$' --output-on-failure
```

The codec lane needs FFmpeg and FFprobe with Opus and VP9 enabled.

### Native packet playback and Vulkan verification

The optional Linux target links libopus and libvpx directly. A host fixture
encodes two seconds of silent stereo and 60 moving 64×64 color tile images
in memory. It submits lossless VP9 key and inter frames and 101 Opus packets.
The decoder accepts trusted lab packets, one visible 8-bit I420 picture at a
time. It handles plane strides, uses studio-range BT.601 conversion and
checks the RGBA bytes against eight fixed colors. Container parsing, seeking,
multiple pending pictures and other color spaces remain outside this test.

Opus lookahead and end padding are trimmed before the audio adapter.
A successful device call retires the preceding buffer. A null drain retires
the final one. At 48 kHz the run retires 375 buffers of 256 stereo frames
each. Video deadlines advance by 1,600 samples. The largest observed
rounding delay is 192 samples (4 ms) on this simulated clock. Packet time,
wall time and acoustic latency are separate quantities.

The negative cases cover invalid dimensions, a truncated first picture,
impossible trim counts, busy picture storage, failed device and display
calls, double drain and a deadline beyond the stream. A 257-frame control
requires two buffers. Only the first frame of the second counts toward
the media clock. The other 255 silent frames cannot release a later picture.

With libopus and libvpx development files available, run the following from
the repository root. The inventory command targets trusted Linux Ninja
builds with shared libraries. It compares the loaded files with the CMake
selection, then hashes both libraries, the codec headers found in Ninja
dependencies and the test binary. It does not establish PS4 provenance.

```bash
cmake -S . -B build/codec -G Ninja -DTOTK_LAB_NATIVE_CODECS=ON
cmake --build build/codec --target codec_contract
ctest --test-dir build/codec -R '^hosted_media_native_contract$' --output-on-failure
python3 tools/host_codec_inputs.py --build build/codec
```

Add `-DTOTK_LAB_NATIVE_CODECS=ON` to the hosted Vulkan configuration to
exercise both loaders. The pinned texture configuration writes each decoded
picture through NVN, stages the dirty texture, samples it in a Vulkan compute
dispatch and waits for the fence before comparing every byte. Two descriptor
slots alternate. Each run checks 983,040 bytes of GPU output. CI requires the
video result for cold, warm, damaged and unwritable driver caches. Use
`python3 tools/host_codec_inputs.py --build build/vulkan --vulkan` for that
configuration. The console targets do not link host encoders or decoders.

### Controller motion calibration and rumble

`pad_motion_contract` checks a hosted model for the DualShock 4 motion and
rumble parts of M8. It removes signed gyro and accelerometer biases, scales
raw samples to degrees per second and g, and clamps values to the 2000 dps and
4 g full-scale ranges. Rumble accepts motor strengths up to 255 with a positive
duration and clears both motors when the duration expires. Disconnect clears
rumble and refuses samples and new vibration commands. Reconnect keeps the
stored calibration. Invalid calibration inputs and out-of-range rumble values
are refused without changing state.

The hosted gyro bias estimator accepts 32 fresh stationary reports within
two seconds. Empty accelerometer reports do not count. Zero angular velocity
with gravity does count. A gap over 50 ms starts a fresh window within the
original deadline. Movement, timeout and disconnect preserve the prior bias.
The fixture accepts 0.875–1.125 g, up to 256 raw gyro counts per axis and
up to 32 counts of spread. These synthetic limits need device validation.
See the [optional external motion check](PLATFORM-REUSE.md#optional-external-motion-check)
for the independent orientation comparison.

The contract reports `PASS pad motion and rumble contract: gyro_dps=2000
accel_g=4 disconnect_zero=1 rejected=1 rumble_ms=60`. This is a synthetic model.
It does not read a controller, define a HID adapter or qualify PS4 device
behavior, motion timing or vibration latency.

### Pad report decoding

`pad_report_contract` checks a hosted decoder for a synthetic 8-byte pad
report. Byte 0 carries face and stick buttons, byte 1 carries an eight-way hat
with a neutral value, bytes 2 to 5 carry the four stick axes and bytes 6 and 7
carry the two triggers. The decoder maps the hat to directional button bits and
feeds the existing logical sample and deadzone translation.

A disconnected report clears the output and does not read stale bytes. A hat
value above eight, or a nonzero reserved hat bit, rejects the report and clears
the output. The contract reports `PASS pad report contract: decoded=11
rejected=4`. This is a synthetic model with a laboratory byte layout. It is not
the console HID report format, a device adapter or evidence of PS4 pad behavior.

### User profile and UI text service

`profile_service_contract` checks a hosted model for the M8 user profile and
UI text service boundary. Profiles use bounded lowercase ASCII ids, valid
non-control UTF-8 display names and bounded language tags. Creation rejects
duplicate ids, malformed names and invalid language tags, and stops at four
profiles. A staged name and language update blocks a second update, commits
with a generation increment and cancel leaves the profile unchanged.

The text catalog holds at most eight localized entries keyed by a bounded
ASCII key and language. Text must be valid non-control UTF-8 within 47 bytes,
so overlong sequences, surrogate encodings and control characters fail.
Lookup checks the requested language first and reports when it used the
fallback language. The contract reports
`PASS profile service contract: profiles=4 texts=8 fallbacks=1 commits=1 cancels=1 rejected=12`.
This is a synthetic model. It does not read console profiles, select a real
system language, render UI text or qualify service behavior on PS4.

### Menu localization by English UI text

`menu_localization_contract` checks a hosted model for menu localization
keyed by English UI text, based on the Mario Kart 8 Deluxe PS4 reference
pattern (MIT) with original synthetic text. A row holds English, Portuguese and
Spanish text. Each text must be non-empty, valid non-control UTF-8 within 63
bytes, and the printf format specifier sequence must agree across the row. A
duplicate English key is rejected and the catalog stops at twelve rows.

The active language is "auto", "en", "pt" or "es", or the system language
when set to auto. An unknown valid system language falls back to English and
counts as a fallback. The resolved language is cached until a language change
increments the generation. Unknown keys and English keep the input text.

A `%%` literal and width or precision flags do not break format agreement, and
mismatched specifiers, a trailing `%` and unsupported conversion letters are
rejected. The contract reports `PASS menu localization contract: entries=12
lookups=10 refreshes=9 fallbacks=1 rejected=20`. This is a synthetic model. It
does not read console settings, select a real system language, render a font
or qualify a console UI service.

### Input latency and A/V drift accounting

`av_sync_contract` checks a hosted accounting model for input-to-present
latency and audio/video drift on a synthetic 48 kHz media clock. It records a
bounded window of four frames. Present timestamps must increase strictly and
may not precede the input timestamp. Latency above the supplied budget counts
as a late input; the absolute audio and video timestamp difference above the
drift budget counts as a drift violation. A full window fails without changing
the record.

The contract reports
`PASS av sync contract: frames=4 max_latency=7200 max_drift=100 late=1 drift_violations=2 full=1 rejected=5`.
This is a synthetic model. It does not measure console input latency, audio or
video device queueing, or presentation timing.

## M9 checkpoint journal

See the [integrated hosted session and M10 comparison guide](M9-M10-REHEARSAL.md) for three fresh launches, per-stage timing and synthetic persistence checks.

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

### Buffer ownership and extended playback

The hosted `media_playback_contract` also runs inside the schema 5 native
diagnostic. Two fixed slots own up to 5,760 interleaved signed 16-bit stereo
frames each. The producer can reuse its source after enqueue. A consumer
holds the front slot until the matching completion. Full and paused queues
reject new submissions. Stop the consumer before resetting the clock.

The accelerated test retires 86,400,000 frames per channel in 480-frame
blocks and checks 54,000 video deadlines at 30 Hz. It includes stale
completion rejection, 180 empty ticks, motion calibration, button release,
rumble cancellation and 180 reconnects. It uses synthetic samples and
timestamps without device output. The separate codec fixture covers decoded
Opus and VP9 timing. Live input, synchronization and device shutdown on PS4
remain open.
