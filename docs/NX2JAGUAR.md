# NX2Jaguar review and PS4 media diagnostic

Reviewed [iHaiDeeZ/NX2Jaguar at b62325b](https://github.com/iHaiDeeZ/NX2Jaguar/tree/b62325bfae250a8cc82fb234e4003cbcbe885ecd).
Its design document identifies the same upstream PC revision prefix
`a08476d1` as the lab. Its application runtime has its own service API,
thread policy, build profiles and memory ownership. The lab keeps its
existing source pins, kit wrappers, CPU settings and executable checks.

## Reuse decisions

| Upstream files | Lab decision |
| --- | --- |
| `runtime/host_audio_ps4.c` | Adapt the signed 5.1 downmix in `src/experimental/audio_grain.c` under the [upstream MIT notice](../licenses/NX2Jaguar.txt). Use the 48 kHz S16 main port, 256-frame output and null drain. Keep buffer ownership explicit in the existing two-slot PCM queue. |
| `runtime/host_input_ps4.c`, `ps4/CMakeLists.txt` | Use the initial user and standard controller with Pad, UserService and AudioOut imports. Compile against OpenOrbis declarations. Feed actual button bits and analog samples to the lab's edge and disconnect model. No private user data is logged. |
| `runtime/platform_ps4.c` | Its four-quarter tracking and lazy direct-memory scheme are relevant to M3. Rounding a protection request inward can leave a logical guard accessible. The lab requires compatible permissions, fault-handler ownership and isolated console evidence before changing this. |
| `runtime/fs_ahead.c`, `runtime/gfx/pipe_ahead.c` | Both use prior observations to predict later reads or pipeline demand. Their file order and pipeline records depend on upstream pack formats. The lab now checks [learned transitions](M5-M6-BRINGUP.md#learned-resource-order) and resource-driven pipeline promotion on synthetic traces. The production policy remains open. |
| `runtime/gfx/vk_backend.c`, `ps4/driver.patch` | Keep the existing staged Vulkan path. The lab's PS4 direct import probe returned -13. A shared-memory path needs independent capability and synchronization checks on our kit. No driver changes were applied. |

The [upstream notices](https://github.com/iHaiDeeZ/NX2Jaguar/blob/b62325bfae250a8cc82fb234e4003cbcbe885ecd/THIRD_PARTY_NOTICES.md)
list separate licenses for derived components. Only the downmix arithmetic
was adapted. No upstream build, generated code, shader pack, runtime tree
or game input is required.

## M8 scope

RPLB00007 is an optional standalone device diagnostic. The main thread
polls the controller and submits silent audio. There is no priority change,
background renderer, vibration or motion capture. Output provides the pace.
If the port fails, input testing continues with a 5 ms sleep. A pad failure
likewise leaves the audio check running.

The first eight seconds feed stereo, the second eight feed six channels.
Each of 3,200 producer blocks contains 240 frames. The adapter preserves
partial blocks, submits 3,000 complete grains and retires the final buffer
only after drain succeeds. The 5.1 order is FL FR FC LFE BL BR. Center and
the matching rear channel contribute at 181/256, LFE is omitted and the sum
saturates to signed 16 bits. The unplayed test vectors cover channel routing,
negative rounding and clipping. Physical output is always silent.

The host contract uses simulated device calls. It checks buffer ownership,
split and multi-grain writes, startup failures, already initialized services,
disconnects, missing input, read errors, failed output, drain, close and an
unrealistically fast clock. The public OpenOrbis headers were also used for a
host syntax check. Hardware ABI, device pacing and the PS4 link require local
verification. This test cannot establish acoustic latency or sustained
playback under load.

```sh
cmake -S . -B build/media -DCMAKE_BUILD_TYPE=Release
cmake --build build/media --target media_device_contract
ctest --test-dir build/media -R '^hosted_media_device_contract$' --output-on-failure
```

See [local build and console instructions](ANTIGRAVITY-PS4-TEST.md#optional-media-device-diagnostic).
