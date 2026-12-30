# Intended integration boundaries

The platform adapters and hosted runtime slices are implemented in part.
See the [PS4 Pro plan](PS4-PRO-BRINGUP-PLAN.md) for the remaining integration gates.

```text
Private user-owned modules -> PC lifter -> private generated C -> PS4 executable
                                              |
                                     Switch/Horizon runtime
                                     /                    \
                          Orbis platform adapter         NVN frontend
                              |                            |
                           ps4-kit                  Vulkan replay backend
                              |                            |
                    OpenOrbis / libkernel       ps4-kit WSI + Mesa RADV
```

## Ownership and conflict rules

- **ps4-kit owns** heap wrapping, stdio synchronization, common thread wrappers,
  crash infrastructure, presentation and shell-managed exit. Do not also link the
  old port's copies of these runtime functions.
- **Game runtime owns** guest address translation, module linking, guest core
  scheduling, Switch services, NVN semantics and guest/GPU synchronization.
- **New platform adapter owns** Orbis VM/page tracking hooks, timing, thread
  interruption, filesystem roots, input/audio backend and capability reporting.
  Write it only after auditing the pinned `runtime/platform/platform.h` and actual
  call sites; do not assume every OS dependency already crosses that interface.
- **Host tools own** lifting/shader translation; they do not run inside the PS4 app.
- **Private outputs** never become dependencies of public CI.

The initial integration target is **1.4.3**. Require explicit `v143` for
every version-dependent step. Reject mixed inputs, including tools defaulting
to `v121`. Verify authorized private inputs before generating a layout.

## Repository layout

- `src/probe.cpp`: original mapping, atomic and thread smoke test, no guest code.
- `scripts/build-probe.sh`: external kit build, conservative parallelism, no install.
- `tools/lab.py`: lock verification, opt-in references, diagnostics, provenance, index guard.
- `tests/`: asset-free tooling tests.
- `refs/`: ignored, pinned and read-only upstream references.
- `private/`, `generated/`, `build/`, `out/`: ignored; no public game artifacts.

The probe does not link Mesa. Its success establishes only a small CPU/runtime
cross-build surface, not Vulkan, controller/audio or Switch compatibility.
