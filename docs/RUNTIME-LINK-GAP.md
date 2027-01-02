# Real runtime object compilation and link gap

The hosted adapter audit now compiles a deliberately selected set of **unmodified
pinned runtime source units**, not substitute functions that return fabricated
success. The source lock is checked before compilation. Logs and undefined-symbol
inventories are retained in private Actions artifacts. No source is copied into
the laboratory or modified under `refs/`, and no generated game layout or RomFS
configuration is invented.

Schema 3 audit evidence additionally records compiler identity, exact compile
flags and SHA-256 hashes of selected source inputs, adapter objects, compiled
runtime objects and both partial links. A reference with tracked modifications
or nonignored untracked files is rejected even if its HEAD matches the lock.
These selected hashes are not a complete transitive-header manifest; ignored
files remain outside the cleanliness check and generated-header gates remain
necessary. The six-query resolution gate has missing-service negative controls.
Hosted end-to-end negative controls use disposable clones to verify tracked-edit,
untracked-header and wrong-HEAD rejection before compilation/evidence generation;
they never change the pinned checkout or fetch additional history.

At pinned reference `a08476d1d70f9b88148bf60b630d14201d849fcb`, these units compile
as host objects: `kernel.c`, `ipc.c`, `fs_host.c`, `dispatch.c`, `hostfn.c`.
The object audit uses the conservative x86-64-v2 baseline and pinned ISA checker;
the executable contract lanes separately use Jaguar flags. Jaguar allows AVX,
whereas this conservative audit deliberately does not.
Three units stop at real generated-header boundaries: `memory.c` and `loader.c`
need `layout.h`; `romfs.c` needs `romfs_config.h`. The gate now enforces these exact
outcomes so a new unrelated compiler failure cannot be mislabeled a known blocker.
Changes to the selected pinned source or deliberate game-free fixture design
require explicit review of the gate, not silent synthetic headers.

A relocatable link combines the five successful objects, resolves actual internal
references and inventories what is still missing. A second relocatable link adds
all original adapter objects, detecting duplicate definitions and verifying that
the unresolved platform set matches the individual-object inventory. This is not
an executable link: libc, pthreads and services supplied by other runtime units
remain undefined. Nothing from this audit is run or packaged.

## Important observed gaps

- Kernel objects still need fibers, asynchronous interruption, native thread IDs,
  thread CPU accounting, usable-CPU discovery, module address information, yield
  and guest-memory commit. These are not covered by the laboratory I/O worker.
  Follow-up: native thread ID and yield now have original adapters and a required
  kernel-import resolution gate; see [thread identity](THREAD-IDENTITY.md).
  Their SDK compilation is not console scheduling validation. The other services
  listed here remain unresolved.
- IPC still requires pointer-readable queries and self-process probe launching.
- Host filesystem runtime code includes writable/save transaction operations,
  directory operations, error reporting, time and disk-space services. The eight
  read-only file APIs do not make that runtime filesystem complete.
  The later query backend now resolves six real imports: kind, link count,
  enumeration, mtime, volume space and thread-local OS error. The audit enforces
  these resolutions; writable operations remain missing. See
  [filesystem queries](FILESYSTEM-QUERIES.md) for deliberate strict semantics.
  A [three-unit executable contract](RUNTIME-FS-HOST.md) now runs unmodified
  `fs_host.c`, `hostfn.c`, and `dispatch.c` together against the production
  POSIX file, query, clock, time, sync, thread, process, alloc, identity, and
  memory adapters with an explicitly test-only synthetic RomFS and loader/config
  harness (`tests/runtime_fs_host_support.c`).
- Dispatch needs allocation, protection and commit statistics. Checked-copy guest
  memory does not supply the runtime's direct-address allocation contract.
  The later native allocation/protection subset now resolves all three imports
  and executes the real dispatcher in hosted contracts; commit statistics report
  documented unknown values. See [dispatcher slice](RUNTIME-DISPATCH.md).
- Host-function registration still depends on loader and kernel services even
  though it has no direct external platform imports in the selected object.
  A [two-unit executable contract](RUNTIME-HOST-CALLS.md) now runs the real
  registry and dispatcher together using explicitly test-only loader/scheduler
  callbacks. Those dependencies remain missing from production integration.

`other_unresolved` includes both legitimate libc imports and runtime cross-unit
dependencies; it is not a list of APIs to stub. Weak linker-section references are
reported separately. Optimizer inlining/dead-code elimination can change object
imports; this inventory is configuration-specific, not a source reachability proof.

The original Linux backend is deliberately not linked alongside the adapters.
Neither is upstream `platform/common.c`, whose events/once/recursive locks would
duplicate the laboratory implementations. Full boot requires a coherent backend
selection, not progressively mixing duplicate platform implementations.

## Dependency provenance record

`tools/dependency_provenance.py` verifies a JSON record that binds a selected
runtime link to the locked sources. The record targets `v143`, names locked
source commits, lists adapter source hashes, records platform declarations and
adapter definitions, lists the required adapter baseline, lists selected units
with their satisfied and unresolved imports, and records desktop exclusions.
Verification rejects a source lock mismatch, an unknown source, a changed or
missing adapter source, duplicate or unexpected providers, an undeclared adapter
definition, a baseline regression and any unresolved platform import. It also
rejects duplicate unit names and an excluded desktop provider. A canonical
SHA-256 digest covers the record; `capture` writes it and `verify` requires it.

`tests/test_dependency_provenance.py` covers validation with synthetic adapter
sources and lock data. The tool does not compile or link runtime code and does
not replace the real object audit, header baseline or console evidence.

## Scope exclusions

No runtime object in this audit is SDK-compiled, no game code or data is linked,
and no generated headers are produced. This supplies a regression-tested view of
the actual integration gap, not evidence that a game-runtime executable exists.
Vulkan/audio/input dependencies, complete renderer linkage, scheduling semantics,
memory budgets and the licensed upstream dependency graph remain separate work.

## Local runtime link preflight

Use the preflight once the candidate runtime and platform objects have been
compiled. It runs a relocatable link on an explicit selection of existing
x86-64 object files and regular static archives. Starting with the entry
object, the linker extracts referenced archive members and rejects conflicting
strong definitions. A required entry or service must have a strong
definition. Every remaining strong and weak import must match its reviewed
list exactly. Internal platform and lab imports must resolve within the
preflight. Select plain ELF objects and regular archives with the target's
linker and symbol tool.

Keep the input inventory, link selection, and report private. Put the
manifest and output directory outside the input root. The report records
selected paths, linker and symbol tool hashes, the input digest, and
differences by symbol binding. Linker diagnostics are written to the same
local directory. The temporary combined object is removed after inspection.
Use an empty import list to see the missing imports at first. Review them
against the intended SDK and runtime providers before recording a baseline.

The plan uses this JSON shape. Substitute names from the candidate build.

```json
{
  "schema": 1,
  "inputs": ["entry.o", "runtime.a", "platform.a"],
  "required_definitions": ["main"],
  "allowed_strong": [],
  "allowed_weak": []
}
```

Run the following with an existing private input root, plan, and selected tools.

```bash
python3 tools/private_link_gate.py capture \
  --root "$RUNTIME_INPUT_ROOT" --manifest "$RUNTIME_INPUT_MANIFEST"

python3 tools/runtime_link_preflight.py \
  --root "$RUNTIME_INPUT_ROOT" --manifest "$RUNTIME_INPUT_MANIFEST" \
  --plan "$RUNTIME_LINK_PLAN" --output "$RUNTIME_LINK_REPORT_DIR" \
  --linker "$RUNTIME_LD" --nm "$RUNTIME_NM"
```

The manifest binds file bytes to the local inventory. The private build must
independently establish that its generated inputs match version 1.4.3.
A successful preflight provides symbol closure for the selected objects.
The complete PS4 link still needs its startup objects, linker configuration,
reviewed SDK imports and segment validation.

The hosted audit at `a08476d1` linked five real runtime units with 22 lab
adapter objects and reported 11 unresolved platform imports. Adding the
existing hosted fibers, interruption functions, and readability backend
resolved ten of them. `plat_mem_commit` remains unresolved in that
31-object link. The hosted fixture's stack-only commit function covers
its synthetic address layout. The real runtime requires the provider to
operate on memory owned by its actual layout. Other runtime and system
imports also remain outside this object selection.

The follow-up adds `native_commit16.c` and `native_vm16.c` to that hosted
selection. All 33 objects link with zero unresolved `plat_` or `lab_`
symbols. The preflight still fails its empty import policy with 184 other
strong imports and four weak imports. Those names include services and
libraries outside the selected slice.

The pinned kernel tests now bind explicit native VM reservations and use
the same commit provider for the main stack. The kernel commits the upper
1 MiB and leaves a 16 KiB prefix reserved. The tests reject foreign,
unaligned, overflowing, cross-boundary, and mixed committed/uncommitted
requests. A rejected request preserves the previously written bytes and
leaves its reserved neighbor untouched. After kernel shutdown the fixture
clears the registry before freeing the mappings.

This provider handles whole 16 KiB pages under the VM's existing quiescence
contract. The real loader and heap have 4 KiB callers. Their layouts and
permission rules must be integrated before selecting the provider for a
private build. It is enabled in the hosted kernel targets.
