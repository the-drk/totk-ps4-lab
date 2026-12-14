# Process-lifetime read-only file mappings

`plat_file_map` in `src/platform/file_posix.c` validates a live regular-file
descriptor and positive representable size, then requests a native PROT_READ,
MAP_PRIVATE view. Empty files, invalid handles, metadata errors and mmap failure
return NULL. The view survives closing the descriptor and unlinking the filename.
The pinned API has no unmap function; successful mappings remain until process
exit. Repeated mapping consumes address space. The caller must know the file size
and never access rounded native-page tail bytes beyond it.

This is not an immutable snapshot. Callers must prevent in-place mutation or
truncation while a view is used; truncating backing storage can cause SIGBUS.
Replace-rename/unlink does not itself invalidate an existing mapping. MAP_PRIVATE
does not grant write permission. No guest mapping, exact reservation, 4 KiB page
emulation, sparse aliasing or executable permissions are implemented here.

Contracts compare a 16 KiB-plus-37-byte synthetic pattern, verify close/unlink
lifetime, empty-file refusal and a real child write fault. A child resets native
fault dispositions before the expected failure, rather than relying on sanitizer
termination as a hardware-protection oracle. Failure controls inject metadata
EIO/EINTR, invalid size/kind and mmap ENOMEM; the handle remains usable afterwards.
These controls do not simulate concurrent truncation or every address-space limit.

SDK archive and hosted-target compilation plus 61 tooling tests pass locally.
The service matrix now demands exactly thirteen contracts and retains clean
input hashes, binary identities and build flags. Console execution and hosted
execution of new mapping controls must be recorded separately.

At `1ccc225`, all thirteen service contracts passed 20 repetitions at O0/O2/O3
ASan/UBSan (780 executions), run `49242510750`; all nine triggered workflows
passed. This includes the expanded append-open/truncate failure controls.
Follow-up integration exercises atomic publication over a live mapped reader:
the old mapping must retain its inode/pattern while newly opened mappings see
each of twenty complete replacement images. This composes real adapter services,
not the pinned game loader or guest memory layer.

At `2cd9706`, this live-reader/atomic-publication composition passed the exact
thirteen-contract O0/O2/O3 ASan/UBSan matrix with twenty repetitions (780
executions), run `49244001743`. All nine triggered workflows passed, including
bring-up/census (`49244001728`). The mapping contract performs 1,200 replacement
publications across that matrix while retaining its original mapped inode.
