# Local validation record

Date: 2026-12-06. No console tests performed.

## Hosted bring-up baseline

The subsequent synchronization run
https://github.com/the-drk/totk-ps4-lab/actions/runs/47689385935 passed reader/writer
and condition-variable contract checks under ASan/UBSan and TSan, plus existing
CPU checks. Events and repeated stress checks were added afterward and require
their own run evidence; earlier green results do not cover later code.

Run https://github.com/the-drk/totk-ps4-lab/actions/runs/47688205823 passed:
ASan/UBSan platform-contract tests, upstream flag checks, atomic differential
checks (8 cases per sequence), and a sampled SIMD differential run (128 encodings,
4 cases, seed 1, no full validity census). Jaguar flags were used for CPU tests.
These are hosted Linux results, not Orbis or console correctness proof.

| Check | Result |
|---|---|
| Python tooling unit tests | 3 passed under WSL Python 3.12 |
| Original host probe | Compiled with Clang 21.1.8; CTest 1/1 passed |
| PS4 cross compilation | Compiled and linked with local ps4-kit/OpenOrbis, Clang 21.1.8 |
| EBOOT conversion | create-fself succeeded |
| OELF structure | Kit `check-oelf.cmake` reported segments OK |
| Reference fetch | PS4 port and PC recomp checked out at locked commits, no scripts executed |
| Vulkan, input/audio, game execution | Not implemented/tested |
| Package/install/console run | Not performed |

Output directory in WSL: `/root/totk-ps4-lab-build/probe`.
The external kit retained its six pre-existing modified toolchain files.
Build provenance records their combined Git diff hash, not the contents.

The minimal PS4 link initially failed create-fself for plain `getaddrinfo` and
`fstatvfs` imports. The scaffold now explicitly retains the corresponding libc
definitions (`getaddrinfo`, `fstatvfs`, `statvfs`) with `--undefined`, consistent
with the kit's documented wrapper-retention requirement. Kit files were not edited.

Additional PC source inspection confirmed Linux-only calls in
`runtime/platform/linux.c`: userfaultfd/PAGEMAP_SCAN, futex syscalls, gettid,
renameat2, signal/thread interruption and a shared synchronous fault handler.
Do not build this file for Orbis or treat it as a drop-in POSIX adapter.
