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

### Hosted resource index replay and cache reclaim

The hosted resource cache model binds a synthetic manifest of resource ids,
offsets, sizes and checksums to an active build identity. It rejects stale
build manifests, unknown ids, out-of-range or oversized entries and backing
bytes whose checksum no longer matches the manifest. Every read is compared
with the synthetic backing file. The eight-slot cache is bounded to 512 bytes
and evicts the oldest entry first.

`resource_cache_contract` checks those rejections, verifies repeated reads
against the backing oracle, compares read-ahead policies and shrinks the
cache under pressure. On a strided sequence with a 64-byte cache, adjacent read-ahead
reads 96 backing bytes instead of 64 because prefetched entries are not used.
On a sequential sequence it turns later requests into hits. Shrinking an
80-byte cache to 32 bytes reclaims 48 bytes and evicts three entries.
Reading all five ids again matches the backing bytes and keeps retained
bytes at 32. The contract reports `before=80 after=32 reclaimed=48` and a
final eviction count of eight after the re-reads.
This is a synthetic model, not the private 1.4.3 layout, a runtime resource
loader or a compressed-resource path.

### Learned resource order

The opt-in `LAB_RESOURCE_LEARN_ORDER` policy tracks 16 transitions in a
fixed table. Two matching observations of a successor allow a single read
into spare capacity. Collisions replace prediction history. Starting a new
sequence retains history within one build. Rebuilding the index clears it.
Demand reads still verify the current backing checksum, including on hits.

| Four strided requests, 64-byte cache | Demand misses | Modeled backing bytes |
| --- | ---: | ---: |
| Demand only | 4 | 64 |
| Adjacent read-ahead | 4 | 96 |
| Learned order after two traversals and cache reclaim | 1 | 64 |

The learned replay consumes all 48 prefetched bytes. A divergent trace
wastes 16 bytes. The fixture checks corruption during prediction, capacity
pressure and build changes. These counters model a small in-memory backing
store. Disk latency, training amortization and production hit rates are open.

### Hosted save atomic publish

`save_atomic_contract` checks a hosted model for save publication based on the
upstream MIT atomic write check pattern. A temporary file is staged, written,
flushed, synced, closed and published through a link or a rename fallback. A
failed flush, sync or close discards the temporary file and keeps the previous
artifact readable. A supported link failure does not fall back to rename. An
unsupported link succeeds through rename when rename succeeds, and a failed
rename keeps the previous artifact. Interrupted or aborted stages discard the
temporary file, and short writes or a skipped sync are rejected.

The contract reports `PASS atomic save contract: failures=5 rejected=14
published=3`. This is a synthetic state machine, not a filesystem adapter, the
PS4 rename candidate or a console durability check.

### Hosted save transaction recovery

`save_recovery_contract` checks a hosted model for transaction recovery after
a partial snapshot removal, based on the upstream MIT save recovery test
pattern. Ready snapshots have strictly increasing generations. Recovery
promotes the newest snapshot payload into the working copy and removes all
snapshot payloads. A protected snapshot stays as a stale entry while removal
is not allowed, and a repeated recovery does not restore that stale payload
over newer work. When removal is allowed, the stale entry clears and the
working copy becomes the committed save. A load-only restart commits the work
copy without a new write.

The contract reports `PASS save recovery contract: snapshots=2 recovered=1
stale=1 committed=2 rejected=8`. This is a synthetic transaction model, not the
guest filesystem, the save commit worker or a console recovery run.

### Hosted profile lock

`profile_lock_contract` checks a hosted model for shared-profile startup
exclusion based on the upstream MIT profile lock check pattern. Lexical dot
segments and registered directory aliases resolve to one profile. A held
profile refuses the same path, a dot-dot path and an alias path while a
separate profile stays independent, because copied lock-file bytes carry no
ownership. Forced owner exit releases only that owner's locks. An unavailable
lock path permits startup without counting as held, and repeated startups
leave it unchanged.

The contract reports `PASS profile lock contract: profiles=8 aliases=1 busy=3
unavailable=1 forced=1 rejected=12`. This is a synthetic lock model, not an OS
file lock, a filesystem adapter or a console profile path.

### Hosted save snapshot equality

`save_snapshot_contract` checks a hosted model for skipping duplicate save
commits and backup churn, based on the commit-snapshot equality pattern from
Weeping of the Empire `save_tree.h` (MIT). The first commit creates no backup.
A later commit with new working bytes copies the previous committed snapshot
to the backup before committing. When the working bytes equal the committed
snapshot, the commit returns unchanged and leaves the commit count, backup and
backup count alone. Empty, oversized and missing working data are rejected.

The contract reports `PASS save snapshot contract: commits=2 backups=1
unchanged=3 rejected=10`. This is a synthetic state machine, not the guest
save tree, a backup file routine or a console save path.

### Hosted ROMFS index invalidation

`romfs_index_contract` checks a hosted model for a synthetic resource index
that becomes stale when its source generation changes, based on the ROMFS index
invalidation test pattern from TOTKDroid (MIT own code). Index entries bind a
bounded path, backing offset, size and checksum. Malformed source tables are
rejected and clear any previous index: empty or duplicate paths, paths over 31
bytes, zero or oversized entries, out-of-range ranges and overlapping ranges.
A read checks the active generation first and returns stale on a mismatch.
Missing paths, short output buffers and changed backing bytes whose checksum
no longer matches are rejected without writing output. A rebuild for the new
generation serves the updated bytes again, and explicit invalidation requires
a rebuild.

The indexed read path also supports a bounded cache. Each index owns its
cache and binds it to the source generation. Rebuilds and invalidation discard
the previous entries. A 16-byte request can prefetch a 24-byte neighbor if
both fit. The same sequence under a 16-byte budget keeps only the requested
resource. The next entry must fit both a free slot and the byte budget before
the cache counts a prefetch. A demand read can replace the oldest entry when
all slots are full, and a growing entry goes through the same capacity checks
as a new one. The hosted model checks the backing checksum even on hits, so
the counters describe logical cache activity.

The contract reports `PASS romfs index contract: files=3 rejected=20 stale=2
rebuilds=3`. This is a synthetic index model, not the private 1.4.3 layout, a
filesystem parser or a runtime loader.

### Hosted module symbol resolution

`module_symbols_contract` checks a hosted resolver for synthetic module
exports and imports. Names are bounded to 31 bytes plus the terminator and
entries are bounded to 64 exports and 64 imports. Each export needs a nonzero
address, a nonzero size and an address range that does not overflow. Every
import must match one unique export from another module with the same function
or data kind. Unresolved weak imports stay unresolved; unresolved required
imports fail. Duplicate export names, self imports, kind mismatches and invalid
entries fail with all outputs cleared.

The contract reports `PASS module symbol contract: exports=3 imports=4 resolved=3
weak_unresolved=1 duplicate=1 missing=1 type=1 self=1 invalid=1`. This is a
synthetic model. It is not an ELF symbol parser, the private 1.4.3 module set or
a loader, and the real runtime symbol resolution remains a link gate.

### Hosted module set and version verification

`module_manifest_contract` checks a hosted model for the M5 version and module
identity check used by the B03 checkpoint rehearsal. A manifest holds the
version triple, a 32-character lowercase hexadecimal build identity and at
most eight modules. Each module has a bounded lowercase name, a nonzero size,
a nonzero checksum and a required flag. Module sets hold the same version and
build identity plus at most eight loaded images.

Verification rejects version and build mismatches first, then a missing
required module, a size or checksum mismatch, or an image that is not in the
manifest. Optional manifest modules may be absent, but a present optional
image must match. Duplicate names, empty names, zero sizes, zero checksums and
full tables fail during construction. A successful check returns a digest over
version, build identity and manifest-order module records; images may arrive in
any order and the digest stays stable across the two valid sets in the contract.

The contract reports `PASS module manifest contract: modules=3 missing=1 hash=2
unexpected=1 version=1 build=1 duplicate=2 invalid=11 full=1`. This is a
synthetic model. It is not the private 1.4.3 module set, a container parser, a
checksum implementation for real images or a loader.

### Private link input gate

`tools/private_link_gate.py` checks a caller-supplied private input directory
against a private JSON manifest of relative paths, byte sizes and SHA-256
hashes. The manifest must target `v143`, and inputs must be regular files with
no symlinks, path traversal or absolute paths. Strict mode rejects extra files.
`capture` records hashes only and refuses to overwrite an existing manifest;
`verify` reports only file count, total bytes and a manifest digest. It never
prints file contents, copies inputs into the repository or runs a link.
The tool and its synthetic tests prepare the private 1.4.3 link gate but do not
supply the generated layout, resource index or module set.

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
`VK_EXT_external_memory_host` is exposed. Device selection requires the
features of `VK_FORMAT_R8G8B8A8_UNORM` (color attachment, blending, transfer
source and destination, sampled image) and `VK_FORMAT_D32_SFLOAT`
(depth/stencil attachment), and the probe prints the observed feature bits
and limits before any workload. Vulkan 1.1 guarantees limits above the small
values the probe uses; uniform-buffer offset alignment is checked when the
buffer is created. When the extension is available
it is enabled at device creation, an aligned host allocation is imported as
a transfer-source buffer and a GPU copy back into the mapped readback buffer
is compared byte-for-byte against the host pattern. The probe reports
`minImportedHostPointerAlignment` and skips this contract when the extension
is absent. The imported buffer declares the host-allocation handle type in
`VkExternalMemoryBufferCreateInfo` so binding imported memory passes
validation. Both hosted targets passed on Mesa lavapipe 25.2.8 with the
synchronization validation layer before the probe's offscreen draws. It also uploads a 64×64 RGBA8
pattern through a host-visible staging buffer into an optimal-tiling texture,
transitions `UNDEFINED → TRANSFER_DST_OPTIMAL → SHADER_READ_ONLY_OPTIMAL`,
retires and zeroes the staging buffer after the upload fence signals, samples
every texel via a combined image sampler in a compute shader, and verifies the
packed readback byte-for-byte against an oracle. It runs 100, 500, 1,000 and
2,500 draws three times each and reports CPU recording time, queue submission
time, render timestamps and fence wait time per sample.

## M6 swapchain presentation and timing

`vulkan_present_probe` creates a 1920×1080 FIFO swapchain with three frames
in flight. Each frame clears the acquired image to a cycling color, writes
start and end timestamps around the render pass, submits, and presents with
the standard acquire and rendered semaphores. The first six frames also copy
one pixel from the swapchain image into a per-frame mapped buffer and compare
it with the expected clear color. The surface must use an R8G8B8A8 or
B8G8R8A8 UNORM format with transfer-source swapchain usage. The probe reports
`color_checks` and `color_mismatches` and fails on a mismatch or missing
check. It also reports the selected format,
image count, mean and maximum recording, submission, present, acquire, fence
wait and GPU times, plus frame-interval p50/p95/p99 and count of gaps over
25 ms. Every 10 seconds it prints a window summary with heap use in MiB. The
default duration is 1800 seconds for the PS4 kit build and 2 seconds for the
hosted build, and an optional argument sets the duration in seconds.

The PS4 target uses `ps4_kit_app`, `ps4_kit_link_mesa` and the kit's
`ps4_vk_wsi.h` VideoOut swapchain. The hosted target uses
`VK_EXT_headless_surface` and `VK_KHR_swapchain` through the standard loader.
On the kit path the probe also logs `flip_info()`, `present_stats()`,
`vblank_rate()` and kit heap use. Hosted runs on Mesa lavapipe 25.2.8 with
the synchronization validation layer pass with six color checks, no
mismatches and no validation errors. The probe waits at `TOP_OF_PIPE` because
the render pass layout transition starts
before color attachment output. Console linking needs the external toolchain
and Mesa libraries, and a 30-minute hardware presentation run remains open.

## M6/M11 presentation counter correlation

`present_counters_contract` checks a hosted model that joins per-frame CPU
replay, GPU execution and wait counters with the presentation interval trace.
A gap over 25 ms is attributed to its largest counter when that counter covers
at least half of the gap; otherwise it counts as unexplained. Ties prefer CPU
replay, then GPU execution, then wait time. The contract reports
`PASS present counter correlation: frames=7 gaps=6 long_gaps=5 cpu_bound=2
gpu_bound=1 wait_bound=1 unexplained=1`.

`vulkan_present_probe` records one sample per frame: CPU replay from command
recording and submission, GPU time from the retired slot when timestamps are
available, wait time from fence, acquire and present calls, and the interval
from the previous present return. It prints one `present_correlation` line
before `present_summary`. The existing presentation run, color readbacks,
per-second lines and summary stay unchanged as the baseline. This hosted
correlation does not replace the console VideoOut run or qualify its timing.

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

### Block-linear textures through Vulkan readback

Set `TOTK_PC_SOURCE` to the clean pinned reference and
`LAB_VMA_HEADER_DIR` to the directory containing the pinned VMA 3.4.0
header when configuring the hosted graphics build. This links the
unmodified `nvn_tex.c` and `tex_deswizzle.c` into both draw probes.
VMA is a header dependency for these units. The hosted check records its
hash and the texture source hashes.

The fixture uses a two-layer RGBA8 array with independent block-linear
addressing. A boxed write crosses both a GOB column and a block row in
the second layer. The CPU verifies the packed bytes and checks that
the first layer stays intact. Pinned NVN deswizzling then fills the
Vulkan staging buffer. The compute sampler checks the entire uploaded
image after transfer and shader barriers. This covers an ordered
conversion and upload with a known descriptor. Live NVN submission
and cache invalidation remain separate integration steps.

## M7 descriptor slots and replay retirement

The draw executable keeps two replay slots with independent textures,
staging buffers, readback buffers, descriptor sets, command buffers and
fences. It records both initial frames before submitting either. The
producer then writes two disjoint rectangles to slot 0's CPU backing while
the preceding submission owns the Vulkan image and staging buffer. The
cache refuses an upload or release at that point and retains both dirty
rectangles. Once slot 0's fence retires, the cache selects two regions
totaling 52 bytes for the next Vulkan upload. Slot 1 keeps its own snapshot
and retires independently. Unused staging bytes are zeroed so an accidental
full upload would fail the oracle.

The pinned hosted path calls the unmodified NVN object frontend's
`nvnTextureWriteTexelsStrided` and `nvnTextureReadTexels` entry points through
synthetic CPU arguments. A scoped backend checks the core-release callback
pair and applies the texture view to a persistent block-linear backing
allocation using the pinned codec. Successful writes notify the texture cache
from the backend callback. The Vulkan transfer then consumes those
packed texels. The fourth frame clears prior readback and samples the resident
image with zero transfers. The oracle compares every pixel across all four
frames, including unaffected regions and the second slot. Hosted initial
recordings use separate workers and command pools, joined before ordered
submission. The standalone kit probe records serially and has a linear
source fallback. Shader generation validates the synthetic SPIR-V for Vulkan
1.1.

The exercised path covers texture calls, dirty upload and fence retirement
with a bounded RGBA8 fixture and a synthetic backend. The full NVN command
decoder, guest memory notifications and object lifetime, general render-target
writeback, and console renderer linkage remain separate integration gates.

```bash
python3 tools/lab.py fetch pc-recomp
mkdir -p build/vma
curl -fsSL https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/v3.4.0/include/vk_mem_alloc.h \
    -o build/vma/vk_mem_alloc.h
cmake -S . -B build/vulkan -G Ninja -DTOTK_LAB_HOST_VULKAN=ON \
    -DTOTK_PC_SOURCE="$PWD/refs/pc-recomp" -DLAB_VMA_HEADER_DIR="$PWD/build/vma"
cmake --build build/vulkan --target vulkan_draw_probe vulkan_draw_kit_contract vulkan_present_probe
ctest --test-dir build/vulkan -R '^hosted_vulkan_(draw_(probe|kit_contract)|present_probe)$' -V
```

The hosted build needs Vulkan headers and a loader, `glslangValidator` and
a Vulkan 1.1 driver. CI selects Mesa lavapipe and runs Vulkan validation on
both submission paths. The kit-style target resolves entry points through
the kit loader ABI and uses an ordered submission with a barrier and fence.

### BC1 upload and partial block update

The draw probes query the Vulkan BC feature and the exact BC1 optimal
tiling sampled-image and transfer-destination flags before enabling the
test. The synthetic 64 × 64 texture contains endpoint patterns with known
RGBA values. The probe copies the full compressed image, inserts a transfer
barrier, and replaces one 4 × 4 block with a second transfer. The compute
sampler compares every pixel against the expected image, including the
updated block and its neighbors. The 2,056 staging bytes include the full
BC1 image and the replacement block.

Hosted CI requires the BC1 pass marker from both submission paths with
Vulkan synchronization validation. A device without support reports
`bc1_sampling=unavailable` and skips only the BC1 case. This establishes
sampling and partial uploads for one compressed format. Compressed
render-target writes, guest BC layout integration and PS4 BC timings
require separate verification.

## M7 pipeline cache keys and bounded warmup

The hosted pipeline warmup model keys each recipe by build identity, device
and driver identity, prepared SPIR-V hash and fixed pipeline state hash.
A stale build key or a full four-entry warmup queue is rejected without
evicting queued work. Duplicate queued keys coalesce. The cache holds at
most 16 recipes and evicts the oldest one first. Rebinding to a new build
drops all queued and cached entries.

`pipeline_warmup_contract` checks the key identity, queue bound and order,
stale build rejection and oldest-first eviction. In both hosted draw probes
the replay pipeline enqueues and consumes one recipe, records a cold miss,
creates the real Vulkan compute pipeline, publishes it and reports a warm
lookup hit as `pipeline_warmup_queue=4 pipeline_cold_misses=1
pipeline_warm_hits=1`. This counter describes recipe lookup. Driver cache
bytes and the restored pipeline are checked separately below.

## M7 bounded producer/recorder handoff

The hosted recorder ring model hands replay frames from a producer to a
single recorder through a bounded ring. The recorder claims queued frames
in sequence order and records one frame at a time. A full ring returns
backpressure without dropping queued work. A producer may reuse a slot only
after the recorder drained its queued and recording work and the slot's GPU
fence signaled; wrong recording or submission order, an early fence or an
early reuse is rejected.

`recorder_ring_contract` fills a two-slot and a four-slot ring, verifies
ordered recording and submission, checks that backpressure rejects overflow,
and confirms that reuse waits for both the fence and the recorder drain. In
both hosted draw probes the replay handoff uses a two-slot ring: the third
handoff reports backpressure, the four frames are recorded and submitted in
order, and each slot is reused only after its real Vulkan fence signals.
The probes report `recorder_ring_capacity=2 recorder_ring_backpressure=1
recorder_ring_fence_reused=4`. This is a hosted model and does not extend the
PS4 serial recording path or qualify queue submission timing on the console.

## M7 pipeline cache artifact identity

`pipeline_cache_file_contract` checks a hosted envelope for a persisted
pipeline cache blob. The fixed-size header holds a magic value, format version,
header size, blob size, build identity, driver identity, GPU identity, a blob
checksum and a header checksum. Both checksums use FNV-1a over little-endian
bytes. Decode rejects missing or truncated data, wrong magic or version, a bad
header size or checksum, empty or oversized blobs, trailing bytes, stale build,
driver or GPU identities, and a changed blob. Failed decodes clear the returned
blob and size.

The hosted Vulkan draw probes also put actual `VkPipelineCache` bytes in
the envelope. The test writes the bounded artifact to a temporary file,
reads it back, and checks recipe identity, driver version, vendor/device
IDs and the Vulkan cache UUID. Stale recipe identity and a changed blob
are rejected before Vulkan receives the bytes. The clean replay frame uses
a new pipeline built with the restored cache and compares every pixel
with the earlier replay frame's oracle.

The probe caps the driver blob at 4 KiB. A larger blob skips the roundtrip
and reports its size. CI requires both hosted draw probes to complete the
roundtrip. Lavapipe returned a 32-byte compatibility header and zero
payload bytes in the local check. Driver cache hits, persistent cache use
across launches and RADV behavior remain open.

## M7 live texture cache invalidation

`texture_cache_contract` checks a hosted model for a bounded texture cache with
live invalidation. Four entries are keyed by guest address, width, height and
format. A new entry starts with a full upload pending. Guest stores mark dirty
rectangles for the next upload; touching or overlapping rectangles merge into
their bounding box, and a full-texture store marks a full upload pending. A
clean resident entry returns no upload rectangles. Stores during GPU use are
tracked and upload only the changed rectangles after the use ends.

Upload while a GPU copy is in flight fails without clearing dirty state. A
changed geometry or format invalidates the old entry, but refused while its GPU
copy is in flight. Eviction picks the oldest idle entry and fails when every
entry is busy. Out-of-range rectangles, unknown addresses, oversized geometry
and small upload capacity fail without changing state. Release removes an idle
entry and refuses an in-flight one.

The contract reports `PASS texture cache contract: slots=4 rects=2 invalidated=2
evicted=3 dirty_merges=1 uploads=8`. The Vulkan replay also uses this cache
for its two resident textures. The hosted backend reports successful texel writes
dirty. Production invalidation still needs to consume guest memory events.

## M7 persistent pipeline cache publication safety

`pipeline_cache_store_contract` checks a hosted persistence model for pipeline
cache artifacts. The caller drives begin, write, flush, sync, close and rename
steps and reports each step result. A short write is modeled by writing the
remaining bytes in more than one call. Rename requires a closed, failed-free
transaction with a complete staged write, a successful flush and a successful
sync. A failed or skipped step fails without changing the previously readable
artifact. Abort discards the staged transaction and keeps the old artifact.

The contract reports `PASS pipeline cache store contract: failures=4 rejected=16
published=104`. It covers the documented TOTKDroid failure cases: short write,
failed flush, failed sync, skipped sync, failed close and failed rename. This is
a synthetic model. It does not perform file I/O, drive a real pipeline cache or
prove console storage durability.

## M7 compressed render-target block tracking

`compressed_target_contract` checks a hosted model for compressed
render-target writes and resolve. Pixels group into 4x4 blocks of 8 bytes and
blocks store in 4x4 block tiles in row-major tile order. Width and height must
be multiples of 16 and at most 64, so every tile is full. A new target starts
with every block dirty and is not resident.

A write rectangle marks every touched block dirty, including partial blocks.
Overlapping writes do not increase the dirty count. Writes during GPU use stay
dirty for the next resolve. A target enters GPU use only when it is resident
and clean, and a second use or an in-flight resolve fails. Resolve emits
contiguous dirty runs in tile storage order and clears the dirty set. A small
output capacity fails without changing the dirty set. The contract reports
`PASS compressed target contract: blocks=256 dirty=2 full=1 busy=2 rejected=16`.
This is a synthetic block and tile model. It is not the NVN layout, a BC1
encoder, a renderer integration or evidence of console compressed-target writes.

## M7 NVN texture lifetime model

`nvn_texture_lifetime_contract` checks a hosted model for shared NVN texture
lifetime based on the TOTKDroid test pattern. Guest objects with the same
texture description share one host texture. Each owner and each descriptor slot
holds its own reference. Re-registering the same texture in a descriptor slot
does not add a reference. A shallow guest copy adds no reference, and finalizing
that copy after the texture is already finalized only clears the copy.

A virtual pool can alias a range of a mapped physical pool only when the byte
count matches its declared size and fits in the physical pool. A rejected map
keeps the old alias. Reinitializing an object with the same description keeps
its texture; a changed description acquires a new texture before releasing the
old owner. When the reference count reaches zero, the texture waits for two
frames before destruction. A full texture table rejects a new description until
the deferred release frees a slot.

The contract reports `PASS nvn texture lifetime contract: retired=4
destroyed=4 rejected=43`. This is a synthetic lifetime model. It is not the NVN
object layout, a real texture owner, a renderer integration or a console driver
path.

## M7 GOB strip deswizzle

`gob_deswizzle_contract` checks a hosted model for block-linear GOB strip
deswizzling based on the TOTKDroid test pattern. Blocks are arranged in
64-byte-wide, 8-block-high GOB tiles. A strip is a vertical group of
`8 << block_height_log2` block rows. The layout builds a bounded mip chain with
aligned levels. The contract converts each level in one call and again as
aligned strips, then compares the linear bytes and checks the trailing guard
bytes. It also checks strip-size bounds against the next level and rejects bad
dimensions, block sizes, mip counts and block-height values.

The contract reports `PASS gob deswizzle contract: cases=5 levels=35 strips=161
rejected=16`. This is a synthetic GOB layout and copy check. It is not the NVN
layout, a texture loader, a renderer integration or a console GPU path.

## M7 linear render-target upload

`linear_target_contract` checks a hosted model for linear texture row strides
based on the TOTKDroid test pattern. A linear render target ignores the
builder's stride value and uses the device row alignment. An ordinary linear
texture honors an explicit builder stride; without one it uses the aligned
pitch. The model copies padded source rows into packed destination rows and
checks the samples and untouched padding. It covers 64 combinations of row
bytes, alignments and explicit-stride modes, plus invalid arguments, short
source buffers and overflow.

The contract reports `PASS linear target contract: cases=64
render_target_ignored=1 explicit_honored=1 rejected=12`. This is a synthetic
copy model. It does not perform a Vulkan upload or prove NVN upload behavior on
the console.

## M7 resident writeback coalescing

`resident_writeback_contract` checks a hosted model for a writeback queue
based on the TOTKDroid test pattern. Partial overlaps stay in submission order.
An exact repeat of source pointer, guest address, length and sequence number
in the trailing run for that sequence is coalesced without an append, even
when other entries sit between the repeats. A new sequence appends the same
range again, and an older sequence no longer coalesces after a newer one. A
non-resident append never coalesces and keeps growing in order.

The contract reports `PASS resident writeback contract: count=4100
coalesced=4094 ordered=4099 rejected=10`. It checks 2048 alternating
overlapping resident appends, sequence boundaries, 4096 non-resident appends,
full-queue behavior and invalid inputs. This is a synthetic queue model. It is
not a GPU copy-back implementation or a guest-memory write path.

## M7 descriptor plan split

`descriptor_plan_contract` checks a hosted model for splitting one descriptor
set into regular and deferred passes based on the TOTKDroid test pattern.
Regular entries are combined image samplers with binding 32 or above, uniform
buffers with binding below 17 and storage buffers. Deferred entries are uniform
buffers at bindings 18, 19 or 20. Entries hold input indices and keep input
order in each pass. Other bindings are ignored, the input array is unchanged,
and rebuilding clears prior counts.

The contract compares the split with a simple two-pass reference over 80 seeds,
every binding count from 0 to 96 and both sets, including boundary bindings,
and reports `PASS descriptor plan contract: cases=15520 regular=... deferred=...
ignored=... rejected=3`. This is a synthetic metadata plan. It is not a Vulkan
descriptor writer, a shader reflection parser or a live binding path.

## M7 SPIR-V cache framing

`spirv_cache_contract` checks a hosted model for SPIR-V cache framing and
shader source identity based on the TOTKDroid test pattern. Framing accepts
only a bounded module with the SPIR-V magic value, a version between 1.0 and
1.6 without reserved bits, a nonzero bound, a zero schema and a complete
instruction walk. It never reads past the supplied word count.

Source identity hashes a byte range with 64-bit FNV-1a and separates the stage
tag and optimized-shader tag. The contract verifies the empty-source value,
content sensitivity and tag separation, and reports `PASS spirv cache framing
contract: words=35 rejected=10 hashes=6`. This is a synthetic framing and key
model. It is not a SPIR-V validator, the Vulkan cache file format or a driver
cache-hit check.

## M7 hosted staging pressure

`staging_pressure_contract` checks a hosted model for a bounded staging
allocator under a synthetic device budget, based on the reserve, spare-block
and trim test pattern from the Mario Kart 8 Deluxe PS4 staging-pressure check
(MIT). Held blocks and one spare block are reserved up front. Required staging
uses aligned space in held blocks, then allocates a block from the remaining
budget, then falls back to the spare block. Optional staging never allocates a
new block and stops before the spare block's reserved tail. A new operation
resets offsets on every active block, and trim frees only non-held blocks
while idle.

The contract checks aligned reuse across 60 operations, one budget block
trimmed for 16 bytes, a spare fallback that stops optional work before the
reserved tail while required staging uses it, a request larger than the spare
block rejected, and a new block preferred when budget returns. It reports
`PASS staging pressure contract: ops=65 blocks=3 reclaimed=32 short_allocs=4
rejected=18`. This is a synthetic allocator model, not a Vulkan memory path,
PS4 staging memory or a driver budget measurement.

## M7 upload batch lifecycle failures

`upload_lifecycle_contract` checks a hosted model for upload batch begin,
recording, submission, retirement and reclamation, based on the PC runtime
`upload_failure_check.py` pattern (MIT) with original synthetic batches. An
injected failure at command buffer reset, fence reset or command begin leaves
no open batch, consumes no slot and records nothing. A failure at flush
allocation, command end or submit discards the open batch without entering the
in-flight ring; only the submit failure counts the attempted submission.

A pending poll or a poll or wait fault keeps the batch and its staging alive.
A completed poll frees staging once, advances the completed sequence and
returns the batch to the spare pool. A failed timeline query clears its output
value, destroys nothing and keeps dead entries; a later successful query
destroys entries at or below the timeline. A full batch pool rejects a new
begin with `LAB_UPLOAD_FULL`.

The contract reports `PASS upload lifecycle contract: begins=8 marks=8
submits=6 faults=9 retired=1 freed=1 destroyed=1 rejected=16`. This is a
synthetic lifecycle model. It does not create Vulkan or command-buffer objects,
run the PC runtime upload path, exercise real driver faults or qualify PS4
staging or submission behavior.

## M7 pipeline state replay cache

`pipeline_state_cache_contract` checks a hosted model for a set-associative
pipeline-state replay cache, based on the PC runtime `pipe_cache_check.py`
pattern (MIT) with original synthetic state bytes. A 32-bit hash over state
length and bytes separates the two tested sizes and changes when any single
byte changes. The cache has eight sets of four ways.

A lookup requires equal length and equal bytes in full. Flipping each byte of a
352-byte state under one forced key produces a miss every time, and a repeat of
the same state hits. A state that matches in full but carries a different
identity is rejected as a conflict. A 352-byte and a 365-byte state with an
identical prefix stay distinct entries. A hit does not move replacement order;
a miss replaces the next way in round-robin order, counts evictions and counts
a tag collision when another entry in the set shares the key with different
state. A different key in the same set uses the same replacement cursor, while
another set stays independent.

The contract also runs a 100,000-state sequence with computed keys across both
state sizes, checks that every repeated state hits, and ends with explicit
collision, conflict and invalid-input checks. It reports `PASS pipeline state
cache contract: sizes=2 slots=32 ways=4 hits=100001 misses=100004
inserts=100004 collisions=1 evictions=99972 rejected=2`. This is a synthetic
cache model. It is not a Vulkan pipeline cache, a graphics pipeline object, the
PC runtime replay path or a PS4 driver cache-hit check.

The M8 `menu_localization_contract` is described in
[M8-M9-BRINGUP.md](M8-M9-BRINGUP.md#menu-localization-by-english-ui-text).

## M7 feedback draw bounds

`feedback_bounds_contract` checks a hosted model for conservative screen bounds
of a feedback draw. It follows the PC runtime `vk_feedback_bounds.h` pattern
(MIT) with original synthetic mesh bytes, matrices and rectangles. A draw that
reads a render target it also writes needs a barrier around its screen area.
The model narrows that area from mesh, transform and projection bounds so a
draw can keep its own barrier.

The contract decodes binary16 values, including subnormal, negative zero,
infinity and NaN. Mesh bounds cover tightly packed float and half-float XYZ
streams and include the origin for an out-of-range robust fetch. Unsupported
strides, short or misaligned sizes, non-finite values and large magnitudes are
rejected. A short unusable allocation tail drops whole vertices and reports a
limited vertex count; a longer tail is rejected. The index bound counts every
16-bit element, including restart markers, and an empty or odd-byte buffer is
rejected. Range checks reject a negative base, an empty range and an end past
the limit.

Box transforms keep the box or widen it with an error term. The contract
checks identity, translation and a quarter turn, then rejects a very large
magnitude and a NaN row. Projection rejects zero or too large dimensions, a
box behind the near plane, a box too deep for one depth range, a box outside
two half-screens and a NaN matrix, then checks the four-pixel screen rect. A
rect rounds outward to whole 8x8 blocks around the picture centre.

Barrier batches share only between immediate neighbours in one pass, fence and
clear count, and only when every earlier rect is disjoint. An overlapping
rect, a changed pass, fence, draw index or clear count, a skipped draw index
and a full batch each start a new batch. An unbounded draw clears the batch.
It reports `PASS feedback bounds contract: decoded=9 bounds=2 limits=3
indices=2 within=2 transforms=3 projections=1 blocks=1 appends=29 shared=20
rejected=21`. This is a synthetic bounds model. It does not run the PC runtime
feedback path, issue a Vulkan barrier or query, or qualify RADV, GPU timing or
console rendering.

## M7 feedback split and layering

`feedback_split_contract` checks a hosted model for splitting pieces of one
feedback draw and ordering them by overlap. It follows the PC runtime
`vk_feedback_split.h` pattern (MIT) with original synthetic index, position and
triangle data. It creates no Vulkan object and does not change the PC runtime
replay path.

The contract copies u8, u16 and u32 indices with a base vertex. It rejects an
empty range, an unsupported type and a negative vertex. Connected triangles
that share a vertex index form one piece run in draw order, and a piece split
around another piece keeps one component root. Position decode covers float32,
binary16, unsigned and signed 16-bit formats, rejects NaN, infinity, large
magnitudes and unknown formats, and distinguishes float distances from raw
integer values.

The model computes the overlap DAG longest-path layer for each run. Box contact
accepts separation up to an epsilon on a flat axis and needs overlap on a thick
axis. An optional triangle surface test requires normals within 60 degrees,
a minimum shared width, a touch threshold and a height gap. The contract checks
disjoint and stacked pieces, paired pieces that force the spatial grid path,
and a 1,000-run grid result against brute-force layers with and without an
epsilon, including large spanning boxes. A zero-extent and a tiny-extent mesh
still layer. A synthetic dome of separate patches has many box layers but one
surface layer, and a second copy above has two layers. Facing, distance, shared
face, sliver, tilted and no-area triangles behave as specified. A dense sample
comparison checks random close triangle pairs.

Without a decreasing layer the model keeps indices in draw order and reports
zero reordered bytes. Otherwise it stable-sorts triangles by layer into uint16
or uint32 storage. The contract verifies the reordered indices for the paired
pieces, checks the monotonic shortcut and rejects invalid layer counts, index
types and reserve sizes. It reports `PASS feedback split contract: decoded=4
overlap_cases=312 layers=17 grid_runs=1000 runs=1000 rejected=15`. This is a
synthetic split model. It does not measure draw-split overhead, issue draws or
qualify NVN replay or console rendering.

## PS4 build and external references

With an existing OpenOrbis sysroot, the locked ps4-kit checkout and built
Mesa archives, run the EBOOT build:

```bash
bash scripts/build-vulkan-probe.sh \
    -DPS4_MESA_SRC=/path/to/mesa -DPS4_MESA_BUILD=/path/to/mesa-build
```

The script builds both `vulkan_draw_probe` and `vulkan_present_probe` EBOOTs.
Run `vulkan_present_probe 1800` on the console for the 30-minute gate.

The locked `e06a015` predates the kit's Mesa patch 0035 (`d01df4b`), which
splits multi-record indirect draws because the console's command processor
hangs on them. The draw probe issues no indirect draws. Build any renderer
that does against a kit containing that patch.

The draw target uses `ps4_kit_app`, `ps4_kit_link_mesa` and the kit's C loader
entry point. That ABI was present at the locked `e06a015` revision and in
the reviewed [ps4-kit head](https://github.com/the-drk/ps4-kit/tree/a59130492a134443ba7ce747e56968127fe11142).
The kit drops binary semaphores on PS4, so the console draw target uses two
command buffers in one ordered submission. The present target uses the kit's
`ps4_vk_wsi.h` VideoOut swapchain through the same `ps4_kit_link_mesa` link.

[Omni-Station](https://github.com/OlusenBg/Omni-Station/tree/040cf0f7bbf925e11582428876df4b39f0251eb4)
is a GPL-3.0-or-later emulator with a different CPU translation path. Its
maintainers report roughly 10 FPS for TOTK on a PS4 Slim. That gives a
comparison point for hardware constraints. The lab keeps its pinned
static recompilation runtime and its own performance qualification.

### M7 bounded BC1 staging

The two hosted Vulkan draw paths transfer a synthetic 64 × 64 BC1 image
one block row at a time. Sixteen 128-byte row transfers and one eight-byte
block replacement reuse a single 128-byte Vulkan staging buffer. Each
intermediate submission retires at its fence before the CPU overwrites staging.
A transfer barrier orders the replacement, and the sampler readback checks
every pixel against the CPU oracle after staging retirement. CI requires the
128-byte buffer, 2 KiB image and 17-copy result from both paths.

The fixture retains a CPU source copy and measures the Vulkan buffer's requested
size. Actual driver allocation size and the cost of serial fence waits on PS4
remain to be measured. Production NVN upload scheduling still needs integration.

### M7 cache persistence across processes

With the pinned platform headers available, the hosted Vulkan targets accept
an optional `TOTK_LAB_PIPELINE_CACHE` path under an existing directory. The
first compute pipeline is created from a bounded cache file after checking
the lab envelope, recipe, driver, GPU and Vulkan header. On a miss, replay
starts with an empty cache. Once the expected pixels match, the existing
atomic file adapter publishes the resulting artifact using a same-directory
temporary file, file sync, rename and directory sync. A publication failure
is reported separately from replay correctness so an unavailable cache
directory does not discard a successful render.

CI checks cold publication, loading in a second process and replacement of a
damaged file in both graphics paths, plus rename failure and temporary-file cleanup. It archives the logs and records the
selected Vulkan loader, ICD, driver and tool fingerprints. Hosted loading
of a valid cache header can succeed with an empty pipeline payload. Measuring
pipeline cache hits and wiring the cache into production NVN remain open.

### M7 boxed RGBA8 render-target writeback

After the depth and blending frame retires, both pinned hosted Vulkan
paths copy a 17 × 17 rectangle from its color attachment into a mapped buffer
with an 80-byte row stride. The transfer uses the attachment layout established
by the draw, a transfer-to-host barrier, a completion fence and mapped-memory
invalidation. The NVN frontend's strided texel calls write the rectangle into
layer 1 of a block-linear texture and read it back into separately padded rows.

The independent address and color oracle checks the yellow drawn pixel,
opaque black clear pixels, row padding, untouched texels in the destination
layer and all of layer 0. The rectangle crosses both a GOB column boundary
and a block row boundary. CI requires the result on both hosted paths. This
covers one RGBA8 writeback path with synthetic storage. Compressed formats,
live guest addresses and PS4 driver behavior remain open.

### M7 boxed BC1 image writeback

When BC1 transfer-source support is available, both hosted paths copy a
12 × 12 texel box from the sampled BC1 image after patching one block.
The box crosses a GOB column and a GOB row. The copy transfers nine
compressed blocks with a 32-byte row stride. The pinned NVN strided
texture calls then write and read that box in layer 1 of a block-linear
BC1 texture. An independent byte oracle checks the replaced block, the
remaining encoded blocks in the box, row padding, untouched destination
blocks and the sibling layer. The copy follows fence retirement and
checks Vulkan synchronization with the same validation lane as RGBA8.

This validates compressed image transfer and storage. Both hosted paths
also encode a 4 × 4 RGBA block taken from the fenced render-target readback.
The fixture encoder accepts at most two opaque, exactly representable RGB565
colors per block. It checks the encoded bytes against a separately specified
yellow-and-black BC1 block, then round-trips them through NVN block-linear
storage. The returned bytes replace one block of the Vulkan BC1 texture.
The sampler compares the new block against the original rendered pixels and
checks every neighboring pixel. A general encoder, GPU-side resolve and
production NVN writeback remain open.

## M7 layered BC replay and alias visibility

The hosted layout contract checks 7,072 combinations of dimensions, layer
counts and padding for 4 × 4 blocks. It rejects a one-byte allocation
shortfall for every combination. A Vulkan array requires a positive layer
count and pitches representable in whole blocks. The byte span stops at the
last payload byte. Budget accounting includes trailing padding. These rules
are stricter than the standalone helper reviewed in
[Platform reuse](PLATFORM-REUSE.md#m7-copy-layout-and-coherence).

Both draw probes copy three 9 × 5 BC1 and BC3 layers through optimal
images. Rows have 64-byte pitch and layers are 256 bytes apart. Six GPU
copies rotate packed rows into a padded window. A global transfer dependency
makes the writes visible to another buffer bound at the same allocation
offset. A second window receives image readback. After the submission fence
and host invalidation, the test compares all 2,304 bytes including untouched
padding. With host import supported, the image reads the same payload directly
from imported memory and the middle staging window must stay untouched.
The pinned builds also pass each readback through three block-linear NVN
layers and check independently initialized output. The unpinned kit path
checks only Vulkan transfers.

The hosted Vulkan workflow runs `python3 tools/check_m7_replay.py LOG...`
on both loaders' cold, warm, corrupt-cache and failed-publication logs.
Each must contain the ordered 18-workload draw matrix, BC transfers,
descriptor retirement, bounded warmup and readback evidence. Missing or
duplicate workloads and validation errors fail the check. A missing external
host memory extension must be reported explicitly. The workflow separately
checks cache state transitions.

Local verification used llvmpipe with Vulkan synchronization validation,
ASan and UBSan. All eight logs passed with direct import available. This
establishes byte equality on synthetic inputs. It does not measure console
memory headroom, RADV pipeline hits or frame time. The two alias handles
cover a single allocation, not arbitrary sparse guest mappings. Production
command replay, guest lifetime integration and production shader identity
still require separate evidence.

## M7 GPU block render passes

The asset-free draw probe now uses an original fragment shader to emit one
packed block per integer attachment texel. It tests already encoded BC data.
It does not encode arbitrary RGBA input or bind a BC image directly as a
color attachment.

| Format | Integer attachment | Payload | Selected block |
| --- | --- | --- | --- |
| BC1 RGBA | R32G32_UINT | 8 bytes | Red, alpha 255 |
| BC3 | R32G32B32A32_UINT | 16 bytes | Red, alpha 128 |

Each case starts with three green layers, two mip levels (18 × 10 and
9 × 5) and distinct unused second color endpoints. The selected middle
layer is copied via a buffer into a 5 × 3 or 3 × 2 integer image. The
render pass loads existing data and draws one triangle scissored to the
bottom-right block. The GPU copies the attachment back through the same
scratch range. That block covers four visible pixels at level zero and
one at level one. A fence precedes host inspection and resource retirement.

The probe compares all 63 encoded blocks, including the other layers and
untouched mip. A separate compute dispatch samples all 180 or 45 visible
pixels of the selected subresource. Pinned hosted builds also round-trip
the three level-one GPU layers through the NVN block-linear converter.
The sampler shader now uses the view dimensions and ignores excess work
items on partial workgroups.

Both hosted loaders passed all four cases under llvmpipe, synchronization
validation, ASan and UBSan across cold, warm, damaged and unwritable cache
runs. The kit-style hosted loader also passed without the pinned PC source.
In temporary negative builds, moving the scissor one block left failed the
encoded comparison and expecting alpha 127 instead of 128 failed sampling.
The cache replay checks exercise the existing compute pipeline cache.
The new graphics pipelines are created separately without a persistent cache.

The hosted gate requires all four GPU markers and both pinned NVN markers.
A device lacking the required image usage reports a skip. Treat that as
missing coverage. Antigravity reported both PS4 cross-builds and segment
checks passed at `c898723`. Console execution remains pending.
[Antigravity build evidence](ANTIGRAVITY-PS4-TEST.md#gpu-block-render-probe-at-c898723). Guest command decoding, arbitrary target lifetimes,
memory pressure and RADV timings remain separate work.

## M7 pipeline warmup under queue pressure

The four-entry warmup queue now serves required work before resource hints
and predictions. It preserves arrival order within each priority. A duplicate
can move to the end of a higher-priority class. At capacity, a higher-priority
request replaces the newest request in the lowest class. A queue full of
required work refuses overflow, including a fifth required request.

The Vulkan descriptor replay fills the queue with synthetic predictions,
rejects one overflow prediction and submits a resource hint followed by the
required compute recipe. It takes one entry and checks its complete key
before creating the pipeline. The replay checks the resulting pixels after
fence retirement. The queue report shows one rejected prediction, two
displacements, one required build and three requests deferred beyond the
fixture's single warmup tick. Those synthetic requests expire with the
fixture. The hosted replay verifier requires that marker in all four
persistent-cache scenarios for each loader. This tests admission and replay
correctness under pressure. The hosted draw probe also reads a synthetic shader identity
and state through the ROMFS cache. The state follows a non-adjacent read
learned on two traversals. The probe rejects stale and damaged inputs before
forming a hint from verified bytes. The required request promotes that same
queued key once. It then creates and exercises the compute pipeline.
Production resource events and console compilation latency remain open.

## M7 texture upload retry

The Vulkan replay now reads dirty rectangles when preparing an upload and
commits them only after a successful queue submission. Committing also marks
the texture in flight. The fence retires that ownership. The caller
serializes cache changes for the selected texture between planning and
submission.

The replay records a two-rectangle update and injects an out-of-device-memory
result at the submission boundary before calling the driver. It verifies
that the rejected upload consumes neither dirty state nor a submission slot
and that a second submitted texture remains protected. A guest write changes
one rectangle before retry. The probe resets and rerecords the command buffer,
uploads both rectangles, checks every sampled pixel after the fence and then
checks a clean replay without another upload.

```text
PASS Vulkan replay upload retry: rejected=1 rectangles=2 bytes=52 retired=1
```

Both hosted loader paths require this marker in all four cache scenarios.
Actual driver allocation failure, device loss and console memory pressure
need separate evidence.
