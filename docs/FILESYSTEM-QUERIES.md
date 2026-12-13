# Read-only runtime filesystem queries

The original `fs_query_posix.c` backend implements six additional pinned platform
services: `plat_fs_kind`, `plat_fs_links`, `plat_fs_list`, `plat_fs_mtime`,
`plat_fs_space` and `plat_fs_os_error`. The required definition baseline is 49.
These services satisfy actual imports of the unmodified pinned `fs_host.c`
object; the hosted runtime audit enforces that resolution. They do not make its
save transactions or writable filesystem operations available.

## Semantics and boundaries

- Paths accept either separator, reject empty/overlong inputs, and remove trailing
  separators except the root. Kind/link-count/mtime use `lstat`: final symlinks,
  including dangling links, are not followed. Mtime reports the symlink's own
  timestamp. This is deliberately stricter than the pinned Linux backend's
  follow-on-mtime behavior and is covered by an explicit fixture.
- Directory enumeration opens the final component with `O_NOFOLLOW|O_DIRECTORY`.
  Entry metadata uses `fstatat` against that open directory descriptor with
  `AT_SYMLINK_NOFOLLOW`; replacing the original pathname inside a callback does
  not redirect later metadata queries into a new tree.
- Names are callback-lifetime values, not retained strings. Ordering is whatever
  the filesystem returns. `.` and `..` are excluded. File sizes are logical byte
  lengths; directories and symlinks report size zero. A callback returning zero
  stops successfully. Recursive callbacks and concurrent separate enumerations
  use independent native streams.
- FIFOs, sockets and devices have no representation in the pinned kind enum.
  Kind returns missing with `ENOTSUP`; enumeration fails rather than presenting
  one as an ordinary file. A failed listing can already have delivered earlier
  entries: callers must discard partial listings when the result is not OK.
- Entry disappearance or metadata/read/close errors propagate. This is stricter
  than upstream Linux's skip-on-metadata-failure behavior and avoids claiming a
  complete successful listing after a failed query. It is not a snapshot: entries
  can be added, removed or changed during traversal.
- Last-failure OS error is thread-local, starts at zero, and survives subsequent
  successful queries. Failures in callbacks on that same thread may update it;
  callbacks on other threads cannot. Output pointers for mtime/space are untouched
  on failure. Space outputs must be distinct; block arithmetic rejects overflow
  and uses `f_bsize` only when `f_frsize` is zero.
- Space follows normal `statvfs` path resolution, including symlinks. Ancestor
  symlinks are not prohibited by the other operations either. Descriptor anchoring
  and final-component nofollow do **not** constitute a path sandbox.
- Interrupted metadata/open/space calls retry. Close operations do not retry
  because a released descriptor may have been reused. `fdopendir` owns a descriptor
  only after success; every failure path closes the appropriate native owner.

## Hosted verification

`fs-query.yml` runs three suites under Clang and GCC at `-O0/-O2/-O3`, all with
ASan/UBSan and Jaguar flags. Each suite repeats 25 times per lane. TSan separately
repeats the concurrent query and descriptor-replacement suites ten times. Clang
static analysis has no suppression of findings.

The query suite covers dangling/file/directory symlinks, hard-link counts,
timestamps, volume statistics, malformed paths, early-stop and recursive callbacks,
special-file rejection, and 4000 concurrent directory listings with TLS errors.
The fault suite injects native failures, EINTR, overflow and invalid native
metadata while checking unchanged outputs and descriptor balance. A separate
2000-iteration mixed success/failure loop runs with a process-local descriptor
limit of at most 64, checking native leak behavior as well as wrapper accounting.
A simultaneous read/close failure verifies that the primary error is retained.
A separate
128-entry independent oracle renames and replaces a directory inside its first
callback; all remaining metadata must still describe the original tree.

Artifacts contain validated exact JUnit coverage, source/reference/compiler
identities, selected effective CMake compiler/linker flags and executable SHA-256
hashes. Only a small allowlist of CMake keys is retained, not unrelated cache
values. Repetition counts come from the workflow
and logs, not from final-outcome JUnit alone. Existing bring-up and optimization
workflows remain additional regression gates.

These are hosted Linux results. The source is included in the PS4 compile-only
archive but has not yet been SDK-compiled or executed on a console in this pass.
Support for `fdopendir`, `fstatat`, nofollow flags and real volume statistics must
be checked against a reproducibly provisioned SDK before claiming PS4 support.
No SDK installation, external kit changes, package build or deployment is involved.
