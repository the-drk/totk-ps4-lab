# Unbuffered process-lifetime append streams

`src/platform/append_posix.c` implements `plat_append_open` and
`plat_append_write`. Open allocates/initializes ownership before touching a file,
rejects final symlinks and non-regular objects, then truncates the regular file.
A mutex serializes complete write loops through a single handle; O_APPEND sets
each native write at the current file end. Short writes and EINTR are handled.
No userspace buffering or fsync is involved. A successful call has reached the
kernel; it does not promise disk durability or all-at-once reader visibility.

The pinned API has no close function: a successful handle and descriptor remain
owned until process exit. Do not repeatedly open streams as a transient resource.
The tests isolate handles in children and use _Exit to avoid pretending the API
offers cleanup. Readers can observe an in-progress append; only completed calls
promise all bytes were written. Failed writes can leave a prefix. There is no
rollback. Mutex serialization applies to one handle, not independently opened
handles or unrelated processes writing the same file. External readers are fine;
external writers/truncation are outside the complete-record guarantee.

Contracts verify four writers producing 400 independently counted 4 KiB records,
no interleaving through the shared handle, truncation of old contents, rejection
of symlinks/directories, empty/invalid requests and availability after immediate
child exit. Failure controls inject EINTR, one-byte writes, zero writes, ENOSPC,
and ENOSPC after a prefix; a subsequent write proves unlock recovery. These are
process-crash controls, not power-loss tests. Additional controls inject open
EMFILE/EINTR and ftruncate ENOSPC/EINTR, verifying failures preserve old contents
and successful retries truncate before writing. Allocation/mutex failures are
not comprehensively injected yet.

Local hosted-target/SDK archive compilation, static analysis and 61 tooling tests
passed. At `1715215`, all eleven service contracts passed O0/O2/O3 ASan/UBSan
with 20 repetitions (660 executions), run `49239664213`. Each append execution
checks 400 records, totaling 24,000 complete concurrent records across the matrix.
No console execution is claimed.
