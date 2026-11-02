# Observer camera: native update phase trace

This is a value-only diagnostic for SMO 1.0.0. It records the start and end of
the original `Scene::movement` call and of `CameraDirector::execute` and
`CollisionDirector::execute` when those execute calls occur on the same thread
inside the selected scene's movement. The movement frame number is an
observer-local monotonically increasing identifier, not a TAS frame number.
Director and Scene values are recorded as addresses only; the trace never
dereferences those objects. The director address identifies the actual object
that called the hook, but is not independently proven to be the primary game
director. No geometry query or camera update is initiated by the diagnostic.

The two native sites are guarded by the 1.0.0 build ID, complete
`CollisionDirector::execute` bytes, the camera execute branch plus target
prefix, the two relocated execute vtable slots, and hook/trampoline branch
reachability. Camera execute begins with an unconditional tail branch to
`0x831994`; the trampoline relocates that branch. Collision execute starts
with a non-PC-relative load, then delegates to the active keeper. Partial
installation is rolled back. These static checks do not establish correct
runtime behavior or that all camera/geometry updates use these entry points.

The trace uses a 128-record ring. The export reports overwritten records,
contended dropped writes, active writers, skipped overlapping/nested scene
movements, and director **events** outside the selected same-thread movement.
An outside call can increment the event count twice, once per entry/exit.
Overlapping/nested movements are not delayed; when one occurs, events from a
nested movement on the same thread can be attributed to its outer context, so
`skipped updates != 0` prevents treating that trace as unambiguous. Other
threads and execution paths are not covered by a same-thread sample. Ticks
and event sequence numbers are sampled at the hooks, rather than proving a
global happens-before order. A trace stopped during movement can lack its end.

Use `Start phase trace`, allow the game to update for several seconds in the
same stage with TAS stopped, then `Stop phase trace` and `Write phase trace to
log`. Teardown and phase tracing cannot be started simultaneously. The camera
and collision hooks still exist while phase tracing is off and may affect
timing; TAS non-interference and actual runtime hook behavior have not been
established. Pointer reuse, stage teardown, individual CollisionParts lifetime,
shared collision scratch, camera query equivalence, and rendering feedback
remain independent unresolved questions. The phase diagnostic alone does not
authorize native geometry collection, collision queries or camera rendering.

Hosted ASan/UBSan checks same-thread event association, excluded other-thread
events, overlap rejection, session transitions, build/version/code/vtable
guards and trampoline reach. The Switch build and local 1.0.0 NSO static
checks pass. The phase hooks and trace need Yuzu verification.
