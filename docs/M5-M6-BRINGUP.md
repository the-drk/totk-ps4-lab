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
publication and recovery after interruption. M5 still requires the
version-verified private layout and resource index, symbol and IPC
integration in the complete runtime link, and the console self-test.

## M6 Vulkan draw and readback

The offscreen executable draws original triangles into an RGBA8 image. Each
draw has a distinct one-pixel scissor and sets the color through push
constants. The CPU checks every drawn and untouched pixel. A barrier
transitions the color image for transfer, a semaphore orders rendering
before readback, and a fence and mapped-memory invalidation make the result
available to the CPU. The probe reuses a fixed set of Vulkan allocations
across all workloads.

The executable reports the selected device, timestamp support and
descriptor and push-constant limits. It runs 100, 500, 1,000 and 2,500 draws
three times each and reports CPU recording time, queue submission time,
render timestamps and fence wait time per sample.

```bash
cmake -S . -B build/vulkan -G Ninja -DTOTK_LAB_HOST_VULKAN=ON
cmake --build build/vulkan --target vulkan_draw_probe
ctest --test-dir build/vulkan -R '^hosted_vulkan_draw_probe$' -V
```

The hosted build needs Vulkan headers and a loader, `glslangValidator` and
a Vulkan 1.1 driver. CI selects Mesa lavapipe and runs Vulkan validation.
PS4 Pro qualification requires the kit, RADV and VideoOut, console format
and host-memory capability checks, compute, depth and blend coverage,
presentation timings, and the 30-minute hardware run.
