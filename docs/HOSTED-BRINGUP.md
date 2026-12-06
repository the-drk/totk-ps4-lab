# Hosted bring-up

Heavy CPU checks run on GitHub's Ubuntu runners, not the developer laptop.
`Asset-free runtime bring-up` runs on relevant main-branch changes and can be
dispatched manually. Jobs are bounded to 15–25 minutes, with stale runs cancelled.
No SDK, game input, private save, generated game code or game shader is used.

## Current checks

- A pinned PC reference is fetched at the commit in `sources.lock.json`.
- Original contract tests compile against its real `platform.h` and exercise
  CAS/xadd conventions, integer counter scaling and MXCSR save/restore.
- The new POSIX time subset runs under ASan/UBSan on the hosted Linux runner.
  It uses monotonic deadlines and interrupt-aware relative sleeps, without Linux
  userfaultfd, futex or clock_nanosleep dependencies. It is not a complete adapter.
- Upstream flags, atomic and sampled SIMD checks run against the locked runtime
  and lifter. Atomic/SIMD cases use explicit Jaguar flags, fixed seeds and a bounded
  sample. SIMD skips the expensive full encoding-validity census.
- A source inventory reports known Linux-only VM/syscall/context dependencies.
- The original page-state model exhausts all 256 permission combinations within
  one 16 KiB host page and tests transactional rejection of invalid ranges.
  Mixed guest permissions are flagged, never silently widened. This is bookkeeping
  only: no Orbis mappings, alias implementation, zero-fill or fault recovery yet.
- CI retains text logs and the inventory as short-lived evidence artifacts.

**Host success is not a PS4 hardware result.** The runner may support instructions
Jaguar does not; compiler flags alone do not audit target attributes or inline
assembly. Exhaustive SIMD coverage, final-object ISA auditing, Orbis compilation
and hardware validation remain separate gates.

## Using Actions

```bash
gh workflow run bringup.yml --repo the-drk/totk-ps4-lab
gh run list --repo the-drk/totk-ps4-lab --workflow bringup.yml
gh run view <run-id> --repo the-drk/totk-ps4-lab --log-failed
gh run download <run-id> --repo the-drk/totk-ps4-lab --dir build/ci-evidence
```

## Cross-compilation policy

No hosted SDK auto-install is enabled. Workspace rules prohibit that, and the
local SDK uses uncommitted kit changes that must not be silently replaced.
Before a hosted EBOOT lane, explicitly approve either a public-source toolchain
bootstrap with immutable hashes and reviewed compatibility patches, or a
license-reviewed, hash-verified SDK/sysroot artifact.

Do not use a mutable `latest` container as an undocumented toolchain pin. MW3
Actions are a procedural reference, not proof their cached SDK or Mesa can be
reproduced unchanged. No game-bearing artifacts may be reused.

## Next implementation gates

1. Establish the CPU/header baseline in Actions; surface integration issues.
2. Extend the tested 4 KiB guest / 16 KiB host page-state model with ownership,
   alias and dirty-generation semantics before implementing kernel VM operations.
3. Define mutex/condition-variable contracts against the guest scheduler; do not
   copy Linux futex code or fake asynchronous interruption success.
4. Approve a reproducible hosted toolchain lane, then cross-build the same contract
   test (`TOTK_PC_SOURCE` is supported by the PS4 CMake build).
5. Add on-console logging and capability reporting before game boot work.
