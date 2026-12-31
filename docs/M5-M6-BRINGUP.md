# Loader and graphics bring-up

## M5 native image relocation

`lab_native_image16_new_relr` builds a private data image, applies ELF64
relative relocations, then seals the final page protections. The guest load
bias is independent of the host mapping address. The supported packed
encoding uses monotonically advancing direct entries and bitmaps. It
rejects unaligned or repeated targets, a leading bitmap, writes to holes or
inaccessible pages, and addend overflow. A rejected image is discarded.
The synthetic contract checks a relocation across a 16 KiB boundary, the
highest bitmap position and consecutive bitmaps, and confirms that a valid
image can be built after malformed inputs.

Existing hosted storage checks cover bounded Zstandard resources, save
publication and recovery after interruption. The hosted kernel now links
the pinned IPC dispatcher. Synthetic CMIF and TIPC requests cover service
manager registration, guest user buffers, clone and close behavior and
transfer-memory handles. Audio and NFC service bodies remain fixtures.
M5 still requires the version-verified private layout and resource index,
symbol resolution and the complete runtime link, and the console self-test.

The hosted standalone runtime self-test now composes the pinned kernel and
IPC with filesystem overrides and the native-page dispatcher. A synthetic
guest writes and commits a save, then reads it while another guest thread on
the same virtual core completes IPC. A fresh launch in a different dispatch
mode verifies the same committed bytes. This closes the hosted composition
checkpoint. See the [combined runtime contract](RUNTIME-DISPATCH.md#hosted-kernel).

## M6 Vulkan draw and readback

The offscreen executable draws original triangles into an RGBA8 image. Each
draw has a distinct one-pixel scissor and sets the color through push
constants. The CPU checks every drawn and untouched pixel. A barrier
transitions the color image for transfer, a semaphore orders rendering
before readback, and a fence and mapped-memory invalidation make the result
available to the CPU. The probe reuses a fixed set of Vulkan allocations
across all workloads. A three-draw control checks depth rejection and
additive blending. A separate dispatch writes a known sequence through a
storage-buffer descriptor and checks every word after a shader-to-host
barrier.

The executable reports the selected device, timestamp support and
descriptor and push-constant limits, plus whether
`VK_EXT_external_memory_host` is exposed. It also uploads a 64×64 RGBA8
pattern through a host-visible staging buffer into an optimal-tiling texture,
transitions `UNDEFINED → TRANSFER_DST_OPTIMAL → SHADER_READ_ONLY_OPTIMAL`,
retires and zeroes the staging buffer after the upload fence signals, samples
every texel via a combined image sampler in a compute shader, and verifies the
packed readback byte-for-byte against an oracle. It runs 100, 500, 1,000 and
2,500 draws three times each and reports CPU recording time, queue submission
time, render timestamps and fence wait time per sample.

## M7 mid-pass uniform snapshots

The 1,000- and 2,500-draw workloads now include paired frames with 38
uniform rewrites within a single pass. Each rewrite writes an aligned slot
and binds its dynamic uniform offset. A slot stays immutable until the
frame fence retires. The color oracle checks which snapshot each draw used,
including after later updates have been recorded. A flush before submission
supports non-coherent host-visible memory. Both the normal Vulkan loader
and the kit-style ordered submission exercise this path.

The 38 rewrites model the frequency reported by the
[legacy PS4 port](https://github.com/iHaiDeeZ/TOTK-PS4/blob/v00.72/README.md).
The hosted probe covers the snapshot lifetime and ordered consumption.
Real NVN commands, parallel replay and PS4 frame timing remain open.

```bash
cmake -S . -B build/vulkan -G Ninja -DTOTK_LAB_HOST_VULKAN=ON
cmake --build build/vulkan --target vulkan_draw_probe vulkan_draw_kit_contract
ctest --test-dir build/vulkan -R '^hosted_vulkan_draw_(probe|kit_contract)$' -V
```

The hosted build needs Vulkan headers and a loader, `glslangValidator` and
a Vulkan 1.1 driver. CI selects Mesa lavapipe and runs Vulkan validation on
both submission paths. The kit-style target resolves entry points through
the kit loader ABI and uses an ordered submission with a barrier and fence.

## PS4 build and external references

With an existing OpenOrbis sysroot, the locked ps4-kit checkout and built
Mesa archives, run the offscreen EBOOT build:

```bash
bash scripts/build-vulkan-probe.sh \
    -DPS4_MESA_SRC=/path/to/mesa -DPS4_MESA_BUILD=/path/to/mesa-build
```

The locked `e06a015` predates the kit's Mesa patch 0035 (`d01df4b`), which
splits multi-record indirect draws because the console's command processor
hangs on them. The draw probe issues no indirect draws. Build any renderer
that does against a kit containing that patch.

The target uses `ps4_kit_app`, `ps4_kit_link_mesa` and the kit's C loader
entry point. That ABI was present at the locked `e06a015` revision and in
the reviewed [ps4-kit head](https://github.com/the-drk/ps4-kit/tree/a59130492a134443ba7ce747e56968127fe11142).
The kit drops binary semaphores on PS4, so the console target uses two
command buffers in one ordered submission. The existing
[`kit-test` sample](https://github.com/the-drk/ps4-kit/tree/a59130492a134443ba7ce747e56968127fe11142/samples/kit-test)
provides a separate VideoOut swapchain and present-timing reference. The
lab build target is offscreen. Console linking needs the external toolchain
and Mesa libraries. Host-memory imports, VideoOut integration and the
30-minute presentation run remain open.

[Omni-Station](https://github.com/OlusenBg/Omni-Station/tree/040cf0f7bbf925e11582428876df4b39f0251eb4)
is a GPL-3.0-or-later emulator with a different CPU translation path. Its
maintainers report roughly 10 FPS for TOTK on a PS4 Slim. That gives a
comparison point for hardware constraints. The lab keeps its pinned
static recompilation runtime and its own performance qualification.
