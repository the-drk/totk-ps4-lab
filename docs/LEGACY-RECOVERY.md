# Existing PS4 port recovery and reuse boundary

## New evidence (2026-12-13)

The original `BelmanteGu/SuperMarioWonderRecomp` URL still returns HTTP 404, but
`BluetufieBugado/SuperMarioWonderRecomp` exposes the **exact required commit**
`f44d1424442a80d35c0a04f30ec15a71efa55796`. It needed an explicit commit fetch:
the normal clone did not contain that historical tree. This is not substitution
of a similar repository or a guessed rebase.

The locked TOTK PS4 reference remains `aa5ad9b01510f3e6cdf6f6c44408bc3a645727ac`.
Its patch passed `git apply --check` and applied to that exact base in an ignored
private checkout. The base MIT license and CONTRIBUTING.md were read. No AGENTS.md
was present. Third-party licenses still apply; no game files were imported.

`tools/recover_legacy.py` repeats exact-base recovery in a new directory only,
verifies the clean locked port, checks BASE.txt, and records base-tree and patch
identity. It never invokes upstream import, seed, build, package or upload scripts.
The isolated hosted workflow runs upstream synthetic tiling, ASTC and GPU-choice
tests under ASan/UBSan with conservative Jaguar flags. These tests are not game
rendering validation or console performance measurements.

## Goal and reuse policy

The goal is a better playable port, not reproducing the reported 2–10 FPS result.
The recovered port reports 80–190 ms draw replay, 35–70 ms guest logic and only
about 10 ms GPU activity per frame; these are author-reported, not independently
reproduced. Lower resolution or copying its runtime does not establish playability.

- Preserve the tested PC runtime/adapters as an independent track.
- Use legacy source as a concrete comparator for platform startup, input/audio,
  services, GPU presentation and game-specific requirements.
- Do not merge lazy mapping, compression, signal handlers, affinity changes,
  parallel draw recording or renderer changes wholesale. Each requires an isolated
  correctness test and measured console evidence before adoption.
- Prefer isolated improvements with fallback, identical correctness cases and
  before/after measurements. Do not promise FPS from hosted timing.
- Stub modules may validate source compilation only; they do not boot TOTK and
  must not be labeled a game build. No generated game headers are fabricated for
  the production PC-runtime integration.

## Remaining exact-port build prerequisites

The legacy CMake links zstd, libnfs, libsmb2, Opus, Mesa/RADV thin archives and
optionally FFmpeg VP9. The current lab's CPU SDK manifest is not a manifest of
those renderer/runtime dependencies. Thin archives require their backing objects;
copying archive names is insufficient. No SDK/dependency installation is authorized
by recovery. A full cross-build and console test have not yet been established.

The earlier assessment's unavailable-base conclusion is superseded by this exact
commit recovery; its ABI, memory-budget and performance cautions still apply.
