# Observer camera: diagnostic reader counter

The incoming research through `1d42279` was checked against the local SMO
1.0.0 executable with `scripts/verify_observer_research.py`; all recorded
instruction and hash checks passed. These checks establish static matches,
not the safety of a runtime hook or the completeness of destruction paths.

`ObserverDiagnosticLease.h` is an **unconnected diagnostic building block**.
It stores epoch, phase and reader count in one lock-free 64-bit atomic word.
Successful admission and quiescing therefore have a single ordering point:
an admission that wins is counted, and an admission after successful
quiescing is rejected. Retirement requires quiescing and zero readers.
Starting a new epoch requires retirement; epoch wrap is rejected.

Control operations may fail under contention and must be treated as failed;
the caller must not block a game thread until they succeed. `release` retries
its atomic operation under contention, so it is lock-free, not wait-free.
Each successful admission requires exactly one release. The counter cannot
identify a double release when multiple readers share an epoch; callers need
scoped ownership and must not copy a future lease token. This object does not
hold pointers, stop the game, protect CollisionParts, or prove a safe phase.

Hosted ASan/UBSan exercises an explicitly held reader during quiescence,
retirement rejection, stale epochs and 1,000 admission/quiesce races. The
target-symbol check compiles the operations using the Switch target flags and
rejects additional undefined dependencies. Neither demonstrates runtime
thread ordering in Yuzu or on hardware.

Before connecting a dummy lease to the trace, verify hook ABI, instruction
relocation, complete site identity and branch reach for both Hakoniwa and E3
pre-start observation. Record failure or contention explicitly, preserve the
identity of the scene and epoch, and never claim that a failed quiesce stopped
admission. The existing trace stops at destructor entry, so an overlapping
reader's later exit would otherwise be invisible. Establish how the diagnostic
captures that exit before interpreting an incomplete trace. The hook must not
wait in a destructor or delay native worker startup. Native geometry, collision
queries, camera updates and observer rendering remain disabled pending their
separate lifetime, timing and isolation evidence.
