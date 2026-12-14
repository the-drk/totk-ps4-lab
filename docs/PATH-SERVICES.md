# Original POSIX path services

`src/platform/path_posix.c` supplies four pinned interfaces without modifying or
copying the read-only reference implementation:

* `plat_full_path`: makes a path absolute against getcwd, normalizes separators,
  but deliberately does not resolve symlinks, collapse `..`, or require existence.
  Checks output capacity before mutation; in-place input/output is supported.
* `plat_file_mkdir_p`: walks/creates components relative to owned directory
  descriptors. Existing directories are accepted; symlink components are refused.
  It is a void API: native errors are best-effort errno only, not an error result.
  Partial directory creation can remain after failure; there is no rollback.
* `plat_file_delete`: unlinks a path without following the final symlink and never
  removes directories. The pinned void interface cannot report success.
* `plat_file_list`: invokes a callback for regular files with a matching,
  case-sensitive suffix; empty suffix matches all regular files. Non-regular
  objects and symlinks are excluded. Metadata uses the opened directory, not its
  mutable pathname. Callback stop is success; iteration/metadata/close failures
  return false. Callbacks may overwrite errno or recursively enumerate.

These helpers are not a sandbox. `..` retains normal filesystem semantics; the
initial current-directory/root choice can race with process-wide chdir. Inputs
and callbacks must remain alive throughout calls. Enumeration is not a snapshot:
concurrent entry removal may fail it; no name is promised to retain its inode
after the callback. Directory durability and exact console behavior are unproven.

Contracts cover capacity/in-place/lexical paths, recursive idempotent creation,
symlink-component refusal, regular/symlink/FIFO/directory filtering, callback
stop/errno changes and parent-path replacement during enumeration. Failure tests
repeat 1,200 iterations under a process-local 64-descriptor limit, injecting
fdopendir/readdir/fstatat/closedir faults and EINTR retries. Additional controls
cover getcwd failure preserving output, mkdir ENOSPC/EINTR and a deterministic
concurrent component-creation EEXIST race. Open/close failures in every
path-construction branch are not yet injected.

Local Jaguar-target compilation, SDK archive compilation, static analysis and 61
tooling tests passed. At `3da7127`, all nine service contracts passed 20 repeats
at O0/O2/O3 ASan/UBSan (540 executions), run `49238944181`. All nine triggered
workflows passed, including complete bring-up/census (`49238944098`), dispatcher,
core candidates, core TSan races, filesystem and I/O stress. The prior census
cancellation does not recur in this run; no policy was weakened to obtain green.
The service evidence inventory now requires exactly nine contracts with clean
pinned input identities. No game data, generated inputs or SDK files are added.
