# Unified asset-free diagnostic

`totk_lab_diagnostic` runs eleven original suites in one process: monotonic time,
allocation, thread/once publication, reader/writer locks and conditions, events,
bounded mappings, pinned CPU-helper/platform integration, extended thread
lifecycle, checked-copy guest memory, instrumented memory tracking/exclusives,
and native recursive mutexes. Schema 4 distinguishes the expanded
suite set from older reports. See [lifecycle/memory details](LIFECYCLE-AND-MEMORY.md).
The CPU helper suite
is now included in a linked PS4 executable, not only in Linux tests. This is not
a linked game runtime. The runner uses the kit's existing shell-managed exit and
does not change heap policy, image guards, priorities, affinity or lazy mappings.

## Results and failures

The PS4 build writes structured begin/suite/summary records to stdout, kernel
debug output and `/data/totk-ps4-lab/diagnostic.jsonl`. It creates only this distinct
laboratory directory, never game/save paths. The append-only report rejects
symlink files, non-regular files and reports beyond 1 MiB; it does not truncate
old results. Move/archive a full report manually before further runs. Records
are small and written immediately, but there is no fsync/durability guarantee.
Individual suite detail remains on stdout, not in the structured journal.
Journal write/close errors make the process result fail; a missing summary means
the run is incomplete, never a pass. A summary written before a late write/close
failure is not alone sufficient evidence: process result and complete records
must also be checked. No console run has validated these I/O paths.

A monotonic watchdog requests process/app exit after approximately 120 seconds;
it does not release mappings under live workers or run normal host teardown.
This is a best-effort userspace watchdog, not a kernel-hang recovery mechanism.
The host CTest runner additionally enforces an external timeout. Thread-creation
failures in the lock/event tests release and join previously started workers.

There is no onscreen result display, controller interaction, package identity,
PKG creation, upload or installation. Do not treat this as console acceptance.

## Bounded VM experiment

`src/platform/lab_vm.c` implements an explicitly separate experiment, **not** the
upstream `plat_vm_*` contract. Anonymous non-executable mappings are limited to
1 MiB. Protection changes use whole granules of at least 16 KiB; individual 4 KiB
guest permissions are rejected, never widened. Single ownership is mandatory;
no read/write may race protection or free. Readback touches only accessible bytes.
Tests cycle all granules through RW, read and none, with boundary checks, invalid
ranges and host-only injected mprotect/munmap errors. No deliberate page faults,
fixed address mappings, aliasing, physical decommit or write tracking is tested.
The kit may eagerly back the initial inaccessible mapping. Metadata changes only
after successful OS calls; partial OS failures cannot be rolled back by this API
and must be fatal to any future runtime integration. Failed unmap retains ownership.

## Build and validate

Hosted bring-up builds and repeats the aggregate suite under ASan/UBSan and TSan.
`tools/check_diagnostic.py` validates exact journal ordering/completeness, append
behavior, a failing negative control and symlink/oversize/FIFO report rejection.

Using an **already provisioned** external SDK and kit:

```bash
TOTK_LAB_EBOOTS=1 bash scripts/build-adapters.sh
```

The runner EBOOT is at
`~/totk-ps4-lab-build/adapters/totk_lab_diagnostic_eboot/eboot.bin`.
`ps4-build-report.json` hashes twelve known synthetic executable/OELF/EBOOT sets
and inventories their ELF undefined symbols. It is not a dependency allowlist,
signature, ABI approval or reproducible SDK attestation. No binaries are uploaded.
The existing kit's six local modifications are fingerprinted and preserved.

## Remaining game-boot gates

1. Review display/result collection and package identity, then explicitly arrange
   console testing of diagnostic exit, timeouts, allocation and protection behavior.
2. Pin reviewed SDK/sysroot inputs before hosted PS4 builds; the old community
   `latest` container is not silently adopted as a reproducible dependency source.
3. Implement real guest address-space layout, 4 KiB permission handling and memory
   write tracking without unsafe permission widening or fabricated API success.
4. Implement fibers, guest thread scheduling and required runtime services.
5. Integrate renderer/graphics dependencies, then private authorized game boot.

The first synthetic PS4 build exists. This does not supply an ETA for TOTK boot.
