# Diagnostic identity and screen specification

2026-12-14: user granted full authorization. The original screen/icon and local
package are implemented; see `CONSOLE-DIAGNOSTIC-RUN.md`. The content label below
is corrected to sixteen characters after the packaging tool rejected the earlier
seventeen-character proposal. Historical unimplemented/pending notes below no
longer describe the current local build; console acceptance remains open.

The user delegated package naming on 2026-12-13. The selected laboratory name is
**Recomp Platform Lab**, with the candidate IDs below. This does not authorize
console deployment, assert ID uniqueness or approve unimplemented display code.

This is a review proposal, not a package configuration. No title registration,
uniqueness or console compatibility is claimed. No retail names, logos, assets,
screenshots or generated game code are used.

## Proposed identity

- Display name: **Recomp Platform Lab**
- Title ID: **RPLB00001** (candidate only; user must check installed-title conflicts)
- Content ID: **IV0001-RPLB00001_00-PLATFORMLAB00001**
- Initial version: **00.01**
- Purpose: original asset-free platform diagnostics, not a game.
- Existing journal path stays `/data/totk-ps4-lab/diagnostic.jsonl`; renaming it
  would complicate retrieval of earlier results and is not part of this proposal.

The candidate content ID uses the common homebrew structure, not an assignment
of publisher identity or an assertion of authorization by a platform holder.
Approval must cover the final name, both identifiers, version and artwork.

## Original screen specification

Proposed layout at 1920×1080, with a 10% safe margin:

```text
RECOMP PLATFORM LAB                                    DIAGNOSTIC 00.01
ASSET-FREE TEST BUILD — NO GAME RUNTIME

Platform checks: running / completed / failed
Suite: <current suite>
Results: <passed> / 11               Persistence: <ok / error>

Results: /data/totk-ps4-lab/diagnostic.jsonl
This build does not load games, saves or game assets.
```

Flat navy background, white text and cyan dividers; amber for running and red
for failure. The icon proposal is an original arrangement of three outlined
memory-page rectangles with a small check mark, without console or game logos.
Status must be expressed in text, not color alone. No animation, game artwork,
network addresses, machine identifiers or filesystem contents are displayed.

This document is a wireframe/specification, **not rendered artwork or an
implemented boot screen**. The current executable emits JSON/debug records and
does not initialize a display. Display implementation requires review of the
existing kit presentation path and an isolated hardware test; adding an untested
GPU path just to claim package readiness is not appropriate.

## Review and execution boundaries

1. Approve or revise the proposed identity and visual specification.
2. Decide whether the first PKG may be **headless diagnostic-only** or must wait
   for a visible screen. A headless package must be clearly labeled and requires
   a known way to retrieve its journal/debug output on the user's console.
3. Explicitly authorize package creation with reviewed existing tools. Package
   creation does not authorize uploading, installation, deployment or releases.
4. Console install/run remains a separate user-authorized operation. Record model,
   firmware, existing-title conflicts, launch, results retrieval, exit and relaunch.
