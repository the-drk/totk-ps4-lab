# First diagnostic package readiness

The first useful PKG should be an **asset-free laboratory diagnostic**, not a
package presented as TOTK or a playable port. Existing synthetic EBOOT conversion
evidence does not establish installability, display output or console correctness.

## Current state

- Original probe and an eleven-suite diagnostic target exist; older revisions
  linked/converted synthetic PS4 EBOOTs. Recent adapter and journal changes still
  need a new SDK build against reviewed toolchain inputs.
- The diagnostic writes bounded progress to a distinct laboratory-only path,
  `/data/totk-ps4-lab/diagnostic.jsonl`, and sends records to stdout/debug output.
  Begin, suite entry/exit and summary now have checked `fsync` checkpoints.
  Flush/close failures cause nonzero status and an explicit persistence error.
  This does not prove power-loss guarantees on console storage. The watchdog
  bypasses stdio/journal locks; a previously flushed suite-entry record identifies
  the last entered suite if it expires.
- The journal never follows a final symlink, accepts regular files only, appends
  without truncation, and caps each file at 1 MiB. It does not rotate or overwrite
  old results; a full journal fails visibly and needs deliberate maintenance.
- Existing kit modifications are preserved. SDK/sysroot and packaging-tool inputs
  are not reproducibly pinned, and hosted SDK provisioning is not configured.
- No package title ID, content ID, artwork or console test result is approved.

## Ordered gates

1. Review exact existing kit/toolchain state; hash compiler, SDK, sysroot and
   packaging inputs without distributing proprietary components or scanning game
   paths. Provision a private hosted build runner only with separate authorization.
2. Cross-build the probe/diagnostic EBOOT at the selected source revision. Check
   undefined imports, wrapper preservation, Jaguar flags and tool/input hashes.
   A host test does not close this gate.
3. Review an original, visibly laboratory-specific app name, title/content IDs,
   boot screen and artwork. Do not reuse the retail game's identity or assets.
4. Obtain explicit packaging authorization after identity review. Build locally
   or on the reviewed private runner; do not upload binaries/releases or deploy.
5. With separate user authorization, install/run on the user's console. Record
   model/firmware, launch, journal retrieval, failures, clean exit and relaunch.
   Display, input/audio and GPU coverage remain separate hardware gates.

## Scheduling expectations

Planning estimate for an initial diagnostic PKG is **1–3 focused working days**
after tool access and identity approvals, if the existing toolchain is usable.
That is not an ETA commitment: SDK/import or packaging incompatibilities can
extend it, and approval/console availability is outside build time. A package
can be produced before the complete game runtime is ready.

There is no defensible date for a TOTK-booting PKG. The production direct-pointer
VM, fibers/preemption, loader/generated layout integration and graphics remain
major unresolved work. Successful synthetic host registry/dispatcher tests are
necessary integration evidence, not a substitute for those systems.
