# Third-party boundaries

No upstream runtime or game code is vendored in this starter. The original
scaffold uses the MIT license in `LICENSE`. Linking or copying additional code
requires a fresh, per-file license review and retained notices.

| External component | Intended use | License boundary |
|---|---|---|
| the-drk/ps4-kit | Optional external cross-build runtime | Kit's MIT license and individual third-party notices apply; its code is not included here. |
| TOTK-PS4 | Read-only reference | Project MIT; dependencies retain their terms; unavailable recompiler base is not reproduced here. |
| totk-pc-recomp | Candidate lifter/runtime, read-only now | Project MIT; consult upstream THIRD_PARTY_NOTICES.md before copying/linking. |
| TOTKDroid | Read-only reference | Do not infer MIT covers an entire APK. Optional LSFG/GPL and other dependency obligations must be assessed separately. |
| OpenOrbis / PacBrew / Mesa | External toolchain/driver | Distinct component licenses; no blanket permission to redistribute SDK or console system modules. |

Source URLs and exact revisions are in `sources.lock.json`. Build outputs linked
against an external kit must carry its required notices if distributed. Outputs
containing recompiled game code or data are private, regardless of scaffold license.
