# Atomic whole-file publication

## Replacement of an existing source file

`plat_file_replace` pins both parent directories, opens a regular non-symlink
source, syncs its data, closes it, performs descriptor-relative replace-rename,
then attempts barriers for both directories. Errors after rename do not imply
rollback. The source pathname must not be concurrently replaced by another
writer between its data sync and rename; POSIX renameat cannot bind publication
to the opened source inode. Directory descriptors pin parents, not child names.
Cross-filesystem rename fails without a copy fallback. Tests cover missing and
non-regular sources, replacement, file/destination-directory/source-directory
sync errors and rename failure. Power-loss and console behavior remain untested.
At `c025db8`, the eleven-contract service matrix passed all O0/O2/O3 ASan/UBSan
jobs with 20 repetitions (660 executions), run `49240494321`. Follow-up controls
also exercise cross-parent replacement and replacing destination symlinks without
mutating their former targets.
The added fixture initially reused the intentionally reserved temporary pathname:
run `49241101880` correctly failed when atomic output refused the collision.
`6e8fd04` separates auxiliary and reserved-temp names and adds source-line failure
diagnostics; all eleven contracts passed 20 repetitions at O0/O2/O3 ASan/UBSan
(660 executions), run `49241454195`. Production collision refusal was retained.

`src/platform/file_atomic_posix.c` implements the pinned
`plat_file_write_atomic` interface without importing upstream implementation code.
It pins the parent directory, exclusively creates `name.<pid>.<tid>.tmp`, handles
short/interrupted writes, syncs file data, closes it, renames within the pinned
directory, and syncs that directory before success. It never truncates/reuses a
stale temporary or follows a final temporary symlink. Path separators normalize
to POSIX form. Empty data is allowed; NULL plus nonzero length is not.

The directory descriptor prevents parent-path replacement between temporary
creation and publication from redirecting the rename. This is not a sandbox:
parent symlinks are followed at initial open. Concurrent hostile mutations of a
writable parent directory are outside this contract. Final target symlinks are
replaced, not followed. Permissions are those of a new 0644 file filtered by
umask, not preserved from an old inode. A stale same-thread temporary makes the
call fail rather than guessing whether it is safe to remove.

Failures before rename preserve the old target and attempt private-temp cleanup.
Failures after rename, including directory sync/close errors, return false but
may leave the complete new target installed. Callers must reconcile the actual
namespace; they must not interpret false as rollback. The implementation does
not retry ambiguous rename or close failures. Cleanup failure is reported as
failure but can leave a temporary for explicit recovery.

## Verification scope

Two hosted contracts cover four concurrent readers during 100 serial replacements
and another 100 replacements from two simultaneous writers,
complete old/new snapshots, empty output, stale-temp refusal, normal cleanup,
short/EINTR/zero writes, ENOSPC, file-sync failure, directory-sync failure,
rename failure, and abrupt child exit immediately before and after rename.
Child-exit controls demonstrate process-crash publication boundaries, **not
power-loss durability**. No disk/controller cache model or PS4 filesystem
correctness is inferred. Allocator, open/close/unlink failure injection and
adversarial parent-directory mutation are not covered yet.

Jaguar-targeted compilation, SDK production archive compilation, static analysis,
61 tooling tests and path guard passed locally. Exact revision `6f07ce4` passed
all seven service contracts at O0/O2/O3 under ASan/UBSan, 20 repetitions each
(420 executions), with exact input/binary evidence in run `49236704928`.
The simultaneous-writer extension at `1c81378` passed the same exact seven-case
matrix (420 executions), run `49237128655`. Each atomic success execution includes
100 serial and 100 simultaneous-writer publications while four readers verify
complete snapshots: 12,000 publications across the 60 matrix repetitions.
All game-derived inputs remain
ignored; no packages, SDK binaries or console execution are involved.

`tools/service_evidence.py` requires exact seven-contract coverage, clean pinned
reference/tracked inputs and records compiler/build options, source hashes and
binary hashes. JUnit retains final outcomes; retained CTest logs provide the
repetition trace. Standard O0/O2/O3 ASan/UBSan service CI requests 20 repetitions.
