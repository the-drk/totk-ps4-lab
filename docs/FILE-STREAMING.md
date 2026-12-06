# Read-only files and staged checked-memory streaming

The adapter now supplies eight upstream file definitions: open, close, positional
read, file/directory existence, size, observable handle identity and whole-file
read. The required external platform baseline rises from 35 to 40 definitions.
This is not a complete runtime filesystem, RomFS mount or game loader.

Paths accept either separator and are bounded by `PLAT_PATH_MAX`. Metadata follows
symlinks and distinguishes regular files from directories and special files.
Open uses nonblocking mode before checking file type so an unopened FIFO does not
hang waiting for a writer. Regular-file reads remain ordinary positional I/O.
EINTR is retried for open, stat, fstat and pread; close is deliberately not retried.
Public handles must remain alive until all readers have finished.

Identity reports device, inode, size and nanosecond modification/change timestamps.
The upstream `create_time` field contains POSIX change time, **not birth time**.
Identity belongs to the open handle: replacing its pathname does not redirect it.
Whole-file reads reject empty/missing/special files and sizes above 1 GiB, loop over
short reads, append a NUL, and update the caller's size only on success. Observable
identity changes or read failures discard the allocation.

`lab_stream_read` is a separate laboratory bridge. It stages at most 1 MiB using
64 KiB positional-read requests, checks observable identity before/after staging,
and commits through one checked guest-memory write. Errors distinguish invalid
arguments, I/O, EOF, identity change, allocation failure and denied guest access.
Before commit, failures leave guest bytes, dirty pages and software monitor
generations untouched. Commit validates the entire destination under the region
lock and participates in dirty tracking and exclusive invalidation. Disjoint
concurrent transfers share a live file handle and serialize only their guest
commits. Destination permissions are checked at commit, not reserved in advance.

Neither identity checking nor staging provides a coherent source snapshot or a
file lock. In-place modifications can escape timestamp observation, and a change
after the final check cannot be detected. A successful call does not prove the
source was immutable. Callers needing that guarantee must supply immutable input
or separate synchronization. The synchronous API does not implement cancellation.
A separate bounded laboratory queue now supplies queued-request cancellation and
owned asynchronous submissions; see `ASYNC-IO-AND-LOCKS.md`. No direct-pointer VM
paging, executable mapping, writable filesystem or GPU upload is implemented.

## Validation scope

Host-only synthetic fixtures test a >2 MiB whole read, empty/missing files,
separator normalization, sparse >1 GiB rejection, symlinks, replacement identity
and FIFO rejection. Link-time syscall wrappers force EINTR, short reads, EOF,
I/O/EFAULT, allocation failure and final identity failure/change, checking output
preservation. Stream tests force all failure categories, verify unchanged bytes
and dirty state, compare 1000 seeded transfers against an independent byte-array
oracle, check exclusive invalidation and run 160 concurrent 256 KiB transfers.

These suites are repeated in hosted ASan/UBSan and TSan lanes. They remain outside
the eleven-suite console diagnostic because temporary-file creation and link-time
fault wrappers are host-specific. Production file and stream sources are included
in the PS4 compile-only archive; its successful build is not an executable file
I/O test. The twelve synthetic EBOOTs do not yet exercise the file/queue bridge.
