# Source and feasibility assessment

Assessment: 2026-12-06. Sources are pinned in `sources.lock.json`. This assessment
examined upstream documentation/build scripts and the local kit/toolchain. It is
**not a full runtime code audit or independent hardware benchmark**.

## Findings and choice

**2026-12-13 update:** an exact-commit public backup of the missing recompiler
was recovered and the locked TOTK PS4 patch applies cleanly. The original URL
still returns 404. See [recovery evidence and reuse policy](LEGACY-RECOVERY.md).
Historical unavailability below is no longer a reason to exclude that reference;
patch application alone does not prove a working build or performance improvement.

| Candidate | Evidence examined | Assessment |
|---|---|---|
| iHaiDeeZ/TOTK-PS4 | README, BUILDING, GAPS, CREDITS, LICENSE, BASE, clone/seed/rebuild scripts | Most useful PS4-specific reference; author reports 2–10 FPS and stopped at v00.72. Required BelmanteGu recompiler is unavailable from its documented GitHub URL. |
| valentderah/totk-pc-recomp | README, architecture, building, AGENTS and platform API documentation | Preferred available lifter/runtime candidate. x86-64 C output, current Linux backend, MIT own code. Not a ready-made PS4 port. |
| mamcjr/TOTKDroid | README and credits | Default execution is native ARM64, not usable on Jaguar. Static recomp path retained for development. Useful NVN/game-fix reference, not primary foundation. Optional LSFG path has GPL obligations. |
| the-drk/ps4-kit | Local README, CMake, environment, public runtime header and sample build | Available external runtime/toolchain integration. Six local toolchain files modified; preserve them and record provenance. Does not implement Switch services or NVN. |
| iHaiDeeZ/SMW / Crema | Availability, TOTK seed script and credits | Historical platform/driver context. SMW build-tree copies and thin archives are not a reproducible fresh dependency installation. |
| Local mw3-recomp | PS4 docs and kit integration references | Useful platform workflow precedent; Xenon/PowerPC runtime is not a Switch runtime. No code imported. |

The previous advice to start directly from the old PS4 port needs qualification:
its scripts fetch `BelmanteGu/SuperMarioWonderRecomp` at
`f44d1424442a80d35c0a04f30ec15a71efa55796`, and GitHub returned **404**.
This means unavailable to this unauthenticated check, not proof of permanent deletion.
The patch cannot recreate the missing base. Do not substitute an unrelated repository
or silently rebase it. A licensed archived copy could reopen this track later.

## Why PC + kit is not just a build-system change

1. **Instruction set:** PC defaults to AVX2/FMA (x86-64-v3). Jaguar has neither.
   Upstream's v2 fallback is a useful reference; choose explicit `btver2` flags,
   inspect inline assembly/target attributes and run instruction-level tests.
   Matching x86-64 alone says nothing about throughput.
2. **Write tracking:** Windows uses write-watch; Linux uses userfaultfd/PAGEMAP_SCAN.
   Neither is an Orbis implementation. PS4's 16 KiB pages differ from finer guest
   tracking. A fault handler must coexist with kit handlers and use signal-safe code.
3. **Memory:** PC Linux documentation estimates about 1.1 GB additional shadow pool
   storage. That approach cannot simply be accepted on a roughly 4.5 GiB direct-memory
   budget. Account for code, guest RAM, GPU allocations, decoded ASTC, stacks and staging
   separately; direct and flexible pools are not interchangeable.
4. **Scheduling:** Horizon virtual-core/priority semantics and the kit's host scheduling
   are different layers. Neither pthread affinity nor a starvation guard replaces
   the guest scheduler. Avoid signal-based preemption until correctness is tested.
5. **Graphics:** Vulkan 1.3 is a requested API level, not proof every extension or
   memory feature works on this PS4 RADV build. Use the kit's WSI/loader, query
   capabilities and validate barriers, formats, descriptor limits and readbacks.
6. **Shaders:** Maxwell-to-SPIR-V translation still needs an available, pinned
   host toolchain and version-matched patches. Pretranslated game shaders stay private.
7. **Platform:** Replace SDL/desktop input, windowing, audio, clocks, filesystem,
   fonts and exception handling. POSIX-shaped Orbis headers do not guarantee Linux behavior.
8. **Compiler:** Upstream documents newer Clang than local Clang 21. GNU extensions,
   `musttail`, vector types and code generation need dedicated compile probes.

## Performance evidence: do not overpromise

Old PS4 maintainer reports: 1,000–2,300 draws/frame; 80–190 ms draw replay;
35–70 ms game logic in slower frames; about 10 ms GPU busy time. Different timings
may overlap; do not sum them into a predicted FPS. Multi-core recording reportedly
lost time due to repeated uniform updates. Memory compression solved capacity,
not demonstrated frame-rate improvement. Lowering resolution cannot fix a CPU-bound replay.

The author's 20 FPS discussion proposes a redesigned renderer and faster lifted
code, not an achieved target. A direct-GNM renderer is a large correctness and
maintenance project, so it is deferred until measured replay work justifies it.
Android flagship or desktop performance does not predict Jaguar performance.

## Local environment

WSL Ubuntu 24.04, Python 3, CMake, Ninja, Clang/LLD 21 and OpenOrbis are present.
Kit: `/root/ps4-kit`, HEAD `e06a0151b4cf139b4184152061d57d43a1476cd9`.
Local changes observed: build-libcxx.sh, build-runtime.sh, env.sh, patch-crt1.sh,
prepare-sysroot.sh and ucontext-overlay.sh (under `toolchain/`). No changes made here.
SDK/sysroot provenance is not yet fully pinned; an EBOOT build alone is not a
reproducible release, a console test, or permission to distribute SDK modules.

## Source links

- https://github.com/iHaiDeeZ/TOTK-PS4
- https://github.com/valentderah/totk-pc-recomp
- https://github.com/mamcjr/TOTKDroid
- https://github.com/the-drk/ps4-kit
- https://github.com/iHaiDeeZ/SMW
- https://github.com/iHaiDeeZ/Crema

Consult the lock for exact revisions; current branch pages may differ later.
