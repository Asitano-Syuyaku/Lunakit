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
checks pass. The first Yuzu observation is recorded below.

## Yuzu observation after `0c7756f`

The exported session 1 reports 3,504 events, 3,376 overwritten by the
128-record ring, 0 contention drops, 0 active writers, 0 skipped updates,
and 0 director events outside the selected same-thread movement. It was
stopped before export. The retained records include complete update frames
580–584, each showing native movement begin → camera execute begin/end →
collision execute begin/end → native movement end, on TLS-derived token
`84004200`, with scene value `21ac2ac030`, camera director `21ac4863a8`, and
collision director `21ac4391e0`. These are pointer values, not a lifetime
guarantee; the thread token is not an OS thread ID.

The trace establishes the recorded ordering for this Yuzu sample and confirms
that both hooks were reached. Only the last 128 events survived, so it does not
establish ordering in earlier overwritten frames, every stage or alternate
update path, all other threads, collision object lifetime or TAS isolation.
Game health was not separately reported with this trace.

## Native camera search sphere trace

The phase trace now also records the existing camera search call at
`CameraArrowCollider::update + 0x90c` (`0x972d7c`). At that exact call, the
center is a three-float value on the live native caller's stack and the radius
is in `s0`. The hook copies their four raw 32-bit representations only while
the selected same-thread movement is being traced. It does not retain the
stack address or issue a second search. The native function at `0x84daf0` is
called exactly once with the original four pointer arguments and radius;
the recorded `collision-user` field is a pointer value, not a director.

At `813cf64`, the only code modified at that site was the original BL instruction. Before
installation, the 1.0.0 build ID, the entire caller and callee hashes, the
original BL word and reachability of the replacement are verified. The
compiled AArch64 callback at `813cf64` was inspected: it preserves `x0`–`x3` and the
single-precision `s0` bits across its logging call before tail-branching to
the original function. The current source also copies float bits without
arithmetic; a hosted test covers signed zero, a NaN payload and normal values.

The site executes on an ordinary native search path even with tracing off,
so this hook adds a call and a flag check to that path. The impact on timing
and TAS determinism is not established. The ring may overwrite earlier
records, and searches on another thread or outside the selected movement are
only counted as outside events. A missing sphere entry can mean the native
call did not run in the retained frames, another path or thread executed it,
or records were lost; it does not identify the native skip condition by
itself. The trace does not establish Scene/CollisionParts lifetime, safely
collect candidates, or authorize a new native collision query. The hook and
its ABI require hardware verification; the Yuzu observation follows below.

### Yuzu observation after `813cf64`

The user reported that the game was working normally after the requested
test. The latest session reported 4,200 events, 4,072 overwritten, 0 dropped,
0 active writers, 0 skipped updates and 0 outside events. The retained records
include search sphere events in frames 583–600, on thread token `84004200`,
inside the selected movement/camera execution. For example frame 583 contains
raw center bits `450fa843 44784eee 45c7d3d5` and radius bits `4402cd7c`
(approximately `(2298.516, 993.233, 6394.479)`, radius `523.211` as
float32). These are one observed game state, not fixed camera parameters.
Earlier frames were overwritten; this run does not establish TAS isolation,
all camera modes or hardware behavior.

### Native candidate count after search

The native camera search callback now also records count and capacity after
the original search returns. The guarded `0x972ddc` push-back function reads
and updates the embedded `CameraArrowCollider+0x20` count and capacity; the
hook's `IUseCollision*` is `CameraArrowCollider+0x10`, so the two 32-bit fields
are at user offsets `+0x10` and `+0x14`. Native caller code itself continues
to use this collider after the search returns. This diagnostic copies only
those two integer fields inside the same synchronous call, and does not read
or retain candidate pointers. It assumes native collider lifetime through
that call; it does not establish independent Scene/CollisionParts lifetime
or prove there is no concurrent mutation.

Each captured search gets an observer-local search ID, recorded at entry and
after return so multiple or nested calls can be matched within a movement.
A count equal to capacity means the native buffer may have saturated, not
that truncation was observed. Partial records can be lost to stopping,
contention or ring overwrite; check paired IDs and counters. Full caller,
callee and push-back function hashes and the original BL are checked before
installation. When a search is captured, the callback now makes a post-return
observation and therefore calls rather than tail-branches to the original
search; the current compiled AArch64 off path still tail-branches. In both
paths it calls the original once with preserved arguments and does not initiate
a second geometry search. Runtime behavior,
TAS timing and the exact observed values remain to be checked in Yuzu.

### Combined collider diagnostics

The same phase trace now includes the native collider update entry and exit,
the first two native input vectors as raw float32 bits, and the search-skip
byte at entry. Each update has an observer-local ID; each search has
its own ID. Search events carry the `IUseCollision*` value, which is the
collider value plus `0x10`. A captured update without a captured search is
not by itself proof of a particular skip or early-return branch. Repeated,
nested, dropped or overwritten events can make an association ambiguous.
The third input vector is deliberately not read: native early-return paths
can avoid using it. Inputs A and B are unconditionally read by the native
function; the skip byte is copied from the currently executing collider, not
from a retained Scene or CollisionParts pointer. Its value can change during
an update, so the entry snapshot does not establish the later value. The exit
event records only the pointer value, without dereferencing
the collider after the native update returns. Native collider lifetime during
the entry reads and scheduling effects of the additional hook remain runtime
assumptions.

Installation first verifies the full unmodified update function, search
callee, candidate push-back function, original BL word and both hook branch
distances. It then installs the nested search BL and the update-entry
trampoline; if the second installation fails it attempts to restore the BL.
The two hooks call the original game functions and do not start extra
searches. Their timing impact exists even while tracing is disabled. The
updated combination has passed host checks and the target build, but has not
yet been observed in Yuzu or hardware.

`python3 scripts/analyze_observer_phase_trace.py /path/to/yuzu_log.txt`
summarizes the latest exported session, pairs uniquely attributable update,
search and result events, compares the native center bits with an emulation of
the float32 midpoint, and reports count/capacity and retained phase ordering.
Float modes, incomplete or ambiguous records, dropped entries, pointer reuse,
and ring overwrite limit interpretation; a midpoint mismatch is evidence to
investigate rather than proof of a game bug. Capacity reached signals possible
saturation, not necessarily truncation. The parser recognizes older sphere
records without search IDs as legacy rather than claiming they were paired.

### Yuzu observation after `8667ed3`

The user completed the combined trace. The exported session contains 11,748
events with 11,620 overwritten, 0 dropped, 0 active writers, 0 skipped
updates and 0 outside events; thus only the last 128 records are available.
There are 12 paired searches, 11 of which match a unique complete collider
update with both inputs. All 11 checked centers match the native float32
midpoint bits, and all 11 radii satisfy the tolerant center-to-B lower bound.
The radius in the paired sample is approximately 1017.157, with two retained
native candidates out of capacity 128. All 11 complete simple phase frames
show camera execute ending before collision execute begins. No sampled entry
flag was nonzero. Search entry-to-result durations in this instrumented Yuzu
sample range from 7 to 34 microseconds; collider entry-to-exit durations are
70 to 240 microseconds. These include tracing overhead, use emulator timing,
and do not establish uninstrumented performance or any deterministic result.
One search starts before the retained collider entry; its missing pairing is
consistent with ring overwrite and is not evidence of an invalid collider.
The user reported completing the test but did not separately report game
health for this run.

### TAS frame and camera snapshot comparison

While phase tracing is active, each movement begin also records the raw STAS
frame after `runTas`, the running, absolute-joystick and end-pending flags,
and the script frame count. A movement ending with the TAS end pending stops
the trace automatically before `STAS::finishFrame`; if the TAS is interrupted
or never reaches that point, stop the trace manually before writing it.

Immediately before native `CameraDirector::execute`, the active trace reads
updater 0's position, target, up, near/far clip, aspect, fovy and main-view
flag. These values precede the current camera execute and can therefore
represent its previous result. The native 1.0.0 constructor and dispatch
instructions and target structure offsets were checked, but the validity and
lifetime of these reads still need runtime confirmation. Only bit copies are
retained; observation and existing hooks can change scheduling.

For two exported traces in the same log, use:

```
python3 scripts/compare_observer_tas_camera.py yuzu_log.txt yuzu_log.txt --baseline-index -2 --candidate-index -1
```

The comparator matches raw STAS frame and end-pending status and compares
exact bits of a single complete main-view pose and projection, joystick mode,
and frame count. Missing, ambiguous, unpaired or outside events result in an
inconclusive status. Both runs must use the same script bytes, game state,
stage and configuration; equal frame counts do not establish these conditions.
The fixed 128-record ring retains only a short tail, so even a successful
comparison covers only retained samples. It does not check TAS inputs, RNG,
gameplay, other views, camera output after execute or uninstrumented behavior.
The observer camera itself is not yet enabled.

### Two Yuzu TAS samples

Two repeated runs exported sessions 2 and 3 with no dropped writes, active
writers, skipped updates or outside events. Both retained eight complete
main-view snapshots: raw TAS frames 181 through 187, including the distinct
end-pending observation at 187. Camera pose and projection bits and joystick
mode match in all eight samples. Earlier records were overwritten, and script
identity, game state, input, RNG, other views and uninstrumented behavior were
not recorded or proven identical. The user was instructed to use the same STAS
and initial state for both runs.

The installed build was compiled before the `tas_total` output was added to
the source. Its absence does not invalidate the recorded pose values, but
script length is unknown and no full comparison should pass on that basis.
The comparator's explicit `--allow-missing-total` option permits examining
older records while returning an inconclusive status when length is missing.

After rebuilding and replacing the mod, the user ran another sample. The new
log records `tas_total 187`; eight complete retained TAS camera snapshots and
their projection values match the previous run. The earlier run lacks the
total field, so the comparator reports the result as inconclusive even though
the recorded camera bits match. The new session also reports no dropped
writes, active writers, skipped updates or outside events. Earlier events were
overwritten; this still provides no full-TAS or observer-camera guarantee.
