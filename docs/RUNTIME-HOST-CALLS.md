# Real host-function registry and dispatcher slice

The host-only executable now links both pinned, unmodified `hostfn.c` and
`dispatch.c` with original native memory adapters. Synthetic functions provide
all guest targets; no game code, generated layout or RomFS headers are used.

## What this exercises

- Real ELF linker sections populated by `HOST_OVERRIDE` and `HOST_OBSERVER`,
  table enumeration, missing-symbol lookup and dynamic override precedence.
  A separate translation unit contributes additional entries, checking section
  traversal across object boundaries rather than just one source's entries.
  The separate rejection executable has no contributing sections; a positive
  control checks its weak absent-section bounds return empty tables/lookups.
- Host-slot registration and same-name/function deduplication; distinct names
  sharing one function still get distinct slots. Names have static lifetime.
- Implicit sealing on the first `rt_call`, idempotent explicit sealing, and real
  dispatch table creation through a synthetic `rt_linked_modules` fixture.
- Eight-argument host-to-guest calls, nested host calls and observer
  `rt_original` calls, with restored PC/LR and preserved synthetic callee-saved
  registers, stack pointer and TLS pointer.
- Modes 0/1/2 and both AB host-window paths. Eight threads make 80,000 calls,
  checking exact real TLS-backed call accounting. Disabled counts and trace-only
  counting are checked separately; reporting happens after threads join.
- The actual host-depth and blocking-name branches in `hostfn.c`, with test-only
  callbacks verifying depth returns to zero, pending notification, and balanced
  away/back callback invocations.
- Thirteen isolated fatal paths with exact exit 70 and diagnostic requirements:
  invalid registrations, late registration/override, capacity limits, argument
  bounds, invalid original calls, direct invalid host entry and return sentinel.

## Explicit fixture boundary

`tests/runtime_hostfn_support.c` is **test-only**. `ldr_count` returns a controlled
fixture value; `ldr_describe` formats synthetic addresses using the real
dispatcher. Away/back callbacks count invocations and validate their token, not
virtual-core ownership or scheduler progress. The host-left callback validates
the synthetic two-integer pending/depth prefix and clears its pending flag.
`rt_linked_modules` describes only the original synthetic functions in each test.
None of these fixtures enters the production adapter archive or console target.

Therefore the results prove routing, registration, argument transport and
accounting within these real runtime units. They do **not** establish relocation,
loader symbol binding, guest ABI preservation by arbitrary generated functions,
core release/rescheduling, asynchronous preemption, or scheduler correctness.

The existing dispatcher workflow includes the new suites in all six optimization
and ASan/UBSan lanes, repeating each ten times. TSan covers both units' positive
concurrent contracts, without intentional fatal/fault children. Evidence enforces
exact JUnit coverage, all fatal-control identities and clean pinned revisions,
and retains selected source and binary hashes. Existing dispatcher/native-memory
contracts remain in the same lanes. All execution is hosted Linux; neither unit
has been SDK-linked or console-tested in this increment.
