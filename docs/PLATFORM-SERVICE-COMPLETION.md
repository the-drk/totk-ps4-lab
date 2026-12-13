# Platform service completion work

The lab is not a bootable game port. Completing a subset must not be presented as
completion of the full platform, consumer integration, or executable link.

## Wall clock and file/directory mutations

Original `clock_posix.c` supplies realtime nanoseconds, UTC/local conversions and
current local time. Overflow, malformed timespec and syscall failures return
failure rather than wrapping. Local time uses the OS-provided timezone; console
timezone configuration remains unverified. No writable console temp path is guessed.

File handles now support positional writes, fsync, resize, exclusive create and
read/write open. The descriptor layout lives in one private header. Short writes
are returned to the caller, not hidden. Mutating file opens reject a final symlink
and nonregular files rather than following an uncontrolled destination. This is
a stricter candidate policy, not a filesystem sandbox or defense against hostile
parent-directory replacement. Failure after exclusive creation can leave an empty
file; callers must reconcile their transaction state.

Directory services add mkdir, unlink, rmdir, hard links and directory fsync.
Removing a symlink to a directory removes the link, not the target. No-replace
rename uses Linux renameat2 without a check-then-replace fallback. The console
implementation returns ENOTSUP until an atomic native primitive is verified;
therefore save transactions are **not console-complete**. A durability failure
after rename reports failure even if the namespace change already occurred.
Caller recovery must inspect state rather than blindly retrying.

`plat_fs_os_error` is preserved across successful calls. Positional write/fsync
use their API's failure return and errno, not a promise to update fs error state.
Concurrent close/resize/rename lifetime coordination remains the caller's job.

Four hosted contracts cover wall-clock conversion/failure boundaries and file
mutation/durability failures. All use synthetic temporary data only. SDK clock
EBOOT/segment and full adapter archive builds passed; none ran on a console.

## Remaining blockers to requested steps 1–3

1. Platform completeness: atomic console no-replace rename, whole-file durable
   replacement, remaining process/module/affinity services and explicit optional
   feature selection. Experimental fibers/interruption are not promoted merely
   because an archive links.
2. Native consumer integration: real loader/memory/IO/renderer consumers still
   require explicit guest/native semantics. The pinned reference stays read-only.
   Standalone helper tests do not close this gate.
3. Full runtime executable: missing generated `layout.h`/`romfs_config.h`, selected
   external libraries and unvalidated graphics archive inputs still prevent an
   honest complete link. No fabricated generated files or success stubs are used.

Hardware correctness remains a separate step; successful SDK builds do not prove it.

## Verification checkpoint

At `3da64e2`, all nine triggered workflows passed, including the new four-service
contract suite at O0/O2/O3 with ASan/UBSan and twenty repetitions (240 executions):
https://github.com/the-drk/totk-ps4-lab/actions/runs/49150020453 .
Broader bring-up, including production symbol inventory and selected runtime
partial links, also passed:
https://github.com/the-drk/totk-ps4-lab/actions/runs/49150020654 .

## Reusable native dispatch consumer

`native_dispatch16` now owns an offset table backed by native VM and reader epochs.
Unlike the earlier test-local transaction, this is a reusable API: validated
expected-value batches, duplicate/out-of-range rejection, cross-page patching,
all-pages-open-before-write and reseal-before-publication. Failed opens roll back
already-opened permissions with slot values unchanged. Failed reseals abort while
admission remains closed; returning to readers with writable dispatch data is not
allowed. Fault injection checks this policy. Allocation/validation is task-cold;
the simple duplicate check is quadratic in batch count and is not a hot-path API.

The API stores uint32 offsets, but the caller still owns guest-address validation,
anchor/executable lifetime and complete-call lease boundaries. It is not silently
injected into pinned `rt_dispatch_reroute`: existing runtime tasks must first adopt
the lifetime contract. SDK EBOOT/segment builds passed for this reusable consumer.
