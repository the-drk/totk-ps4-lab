# Experimental fiber/interruption composition

The isolated `fiber_contract` combines the original migratable SysV contexts,
native-owner interruption registration, guarded alternate signal stacks, stack
growth, and native guest-page dirty faults. These candidates are not production
platform definitions and do not establish the console signal ABI.

The strengthened control holds the fiber in an acknowledged busy phase on each
of two native owners, before and after its first migration. For twenty captures
per owner, the controller requires a nonzero RIP and captured RSP inside the
fiber's actual stack reservation, observes a stationary atomic progress counter
while stopped, then resumes without redirecting execution. Only after all twenty
captures does it release that phase. This avoids treating arbitrary owner-thread
captures (possibly on their root stacks) as in-fiber interruption evidence.

The existing 2,000 migrations, callee-saved GPR/MXCSR/x87 preservation, stack
growth, native TLS identity, guest dirty faults and 200 opportunistic owner
interruptions remain required. Actual stack capture on both owners is necessary
but not sufficient for real scheduler cancellation, redirected unwinding, guest
SVC handling, loader integration or console correctness. No arbitrary interrupted
C frame is redirected by this control. Quiescence and lifetime rules still apply.

At `333a4e2`, the strengthened control passed the full seventeen-contract
O0/O2/O3 ASan/UBSan matrix with twenty repetitions (1,020 executions), run
`49244598084`. Across its sixty executions, the fiber contract required 2,400
actual in-fiber captures, split equally between the two migration owners. Local
Jaguar compilation, 61 tooling tests and tracked-path/diff guards also passed.
This remains hosted evidence, not console execution or production integration.
