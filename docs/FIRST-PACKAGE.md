# First diagnostic package readiness

The first useful PKG should be an **asset-free laboratory diagnostic**, not a
package presented as TOTK or a playable port. Existing synthetic EBOOT conversion
evidence does not establish installability, display output or console correctness.

## Current state

**2026-12-14 update:** full user authorization received for asset-free packaging
and console work. The visible CPU-rendered status screen and original geometric
icon are implemented. A fresh manifest-verified SDK build and local diagnostic
PKG pass EBOOT/safeguard and package hash/signature checks. No hardware run yet.
See `CONSOLE-DIAGNOSTIC-RUN.md`; earlier pending-approval notes below are historical.

- Original probe and the current eleven-suite diagnostic now freshly link and
  convert to EBOOT using the existing WSL SDK (2026-12-13). The complete adapter
  archive also cross-builds. This is not console validation.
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
- Existing kit modifications are preserved. A private selected-input manifest
  fingerprints 5,924 toolchain files and verifies drift before/after readiness
  builds. This is not complete SDK pinning or a hermetic build: host shared
  libraries, compiler resources and packaging runtime dependencies remain outside
  its coverage. Hosted SDK provisioning is not configured.
- No package title ID, content ID, artwork or console test result is approved.
  See [identity/screen proposal](PACKAGE-IDENTITY-PROPOSAL.md), including the
  explicit headless-versus-visible-screen decision needed before packaging.

## Existing-tool readiness build

`tools/toolchain_manifest.py capture` creates a new private baseline only (never
overwrites one). Review it before setting `TOTK_LAB_MANIFEST` and running
`bash scripts/build-readiness.sh` in the provisioned Linux environment. The script
verifies selected inputs before/after build, builds only the probe/diagnostic
EBOOTs plus adapter archive, and writes hashes, provenance and selected linked
safeguard/import checks. It does not source the kit's environment script, install
anything, package or deploy. Keep the manifest and binary evidence private.

The 2026-12-13 build is under `/root/totk-ps4-lab-build/readiness-20261213`.
The selected-input manifest is `private/toolchain-20261213.json` (ignored), SHA-256
`6fd8f3efd58c6b60da6d137286f5e724ec90726dec432b8fd72d156dd597034c`.
Do not describe this local compatibility result as reproducible hosted evidence.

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
