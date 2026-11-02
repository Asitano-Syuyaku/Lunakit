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

The diagnostic is now connected to the existing movement hook and to three
additional function-entry hooks. Hakoniwa `exePrepare` (`0x5119c4`) is before
the base scene pointer is cleared; `exeDeleteScene` (`0x511a60`) is before a
possible worker start; E3's handler (`0x50d330`) is also before a possible
worker start. These are function-entry observations, **not an assertion that
every invocation starts the worker**. Verified 1.0.0 function hashes, hook
reachability and trampoline reachability gate installation. The displaced
entry instructions are register/stack loads or stores, not PC-relative; the
E3 handler's boolean return and the Hakoniwa entry signatures follow the
inspected machine code. No scene object or geometry is dereferenced by this
diagnostic, though the live sequence/state object's scene pointer field is read
to match its value. Startup of the native worker is never blocked by the gate.

For each movement hook, a dummy reader is acquired and released in scope;
pre-delete entry, worker entry and destructor entry attempt quiescing. A
contended failed transition is recorded as `quiesce FAILED`; it is not treated
as success and the game continues. Recorded epoch/phase/readers are a separate
atomic snapshot sampled after the event's operation, so concurrent operations
may occur between that operation and the snapshot or log insertion. The ring
can overwrite older records and may drop contended writes. All these limits
must be considered when interpreting a trace.

Unlike the previous diagnostic, this trace **does not stop at the destructor**:
an in-flight dummy reader must be able to record its later exit. After the
stage move, stop it manually and then write it to the log. Stopping while a
reader is active can omit its exit; a new session is rejected until old
readers drain and the diagnostic state can retire. A trace left running across
scene address reuse can attribute later value-matching events to the old scene;
stop it promptly after the tested transition. All observations are diagnostic
only and cannot prove that all game deletion paths or individual parts
lifetimes are covered. Native geometry, collision queries, camera updates and
observer rendering remain disabled pending their separate evidence.

## Yuzu observation after `a0098ca`

The user ran the requested transition and exported the trace. The log reports
session 1, `events=5936`, `dropped=0`, `writers=0`, `stopped`. Only the last
128 records (`#5808`–`#5935`) remain in the circular buffer. They contain
repeated movement and rejected dummy admissions for scene value `21ac2ac030`,
epoch 1, phase 1 (Quiescing), readers 0. Those entries use TLS-derived thread
token `84004200`; it is not an OS thread ID. No prepare, deletion-state, worker,
destructor, dummy-acquire, dummy-release or quiesce-failure event appears in
the exported window. Their absence is not evidence they never occurred: they
could have been overwritten. `dropped=0` counts contention drops, not ring
overwrites. The user reported completing the procedure; game health was not
separately reported in this turn.

The first quiesce point and destruction order therefore cannot be inferred
from this trace. For the next diagnostic design, retain transition events and
reader outcomes across the whole session without allowing repetitive rejected
admissions or movement events to overwrite them; expose overflow and any
unrecorded event counts. Preserve observation of a reader exit after destructor
entry, keep all hooks nonblocking with respect to the game, and independently
review the resulting trace before drawing lifetime conclusions. A repeated
Yuzu test is useful only after this recording limitation is addressed.

### Follow-up: suppress repetitive records

The trace now suppresses movement begin/end and rejected dummy admissions
after the observed phase ceases to be Active, and records only the first
successful observation of each pre-delete state entry. Failed quiescing
attempts are still recorded and do not suppress a later successful entry.
Worker entry, destructor entry and dummy-reader release remain recordable,
including a release after destructor entry. The log reports how many repetitive
events were suppressed. An isolated test simulates 6,000 repetitions and
confirms that transition, failure, worker, destructor and reader-release
records remain in the 128-slot ring.

This reduces the observed overwrite pattern; it does not guarantee retention
of every important event if many critical events occur or writes contend. The
first state-entry marker is selected before inserting into the trace: if its
insertion is dropped due to contention, the dropped count must be considered.
The filter was subsequently exercised in Yuzu as described below.

### Yuzu observation after `de0ad52`

The user repeated the procedure. The latest exported session reports
`events=2534`, `dropped=0`, `writers=0`, `stopped` and 1,806 repetitive
records suppressed. Scene pointer value was `21ac2ac030`; the last retained
dummy reader release was event `#2531`, thread token `84004200`, phase Active,
readers 0. Hakoniwa delete worker entry `#2532` and StageScene deleting
destructor entry `#2533` were on token `8400e200`, phase Quiescing, readers 0.
The last release and worker entry ticks differ by approximately 622.768 ms;
this is an observation, not a promised grace period. Tokens are TLS-derived,
not OS thread IDs. The sampled reader count concerns dummy observers only.

No Hakoniwa prepare, Hakoniwa delete-state or E3 delete-state event appears in
the retained window. In particular, phase was still Active at `#2531`, and the
worker hook itself can switch it to Quiescing. The exported data does not show
a pre-worker quiesce for this run. Possible explanations include a path that
did not call the hooked entries and a scene-value mismatch at the earlier
hooks; distinguish these by analysis or a suitable value-only diagnostic,
without assuming either. The suppressed post-quiesce events can include
value-matched movement from a subsequently reused scene address; the log does
not establish whether that happened. This one run does not establish all-path
ordering or safe native object lifetimes. The user confirmed completion, but
did not separately describe game health.

### Dispatch correction and expanded diagnostic (2026-11-03)

The incoming binary audit identified that the normal Hakoniwa Nerve dispatch
does not call the previously hooked standalone methods. The hooks now target
`0x511ABC` and `0x511AEC`, pass both `(Nerve*, NerveKeeper*)` to the original,
and obtain the state from the keeper. Complete function hashes and the two
relocated Nerve vtable slots must match before any trace hook is installed.
Counts of entry calls and matching scene pointer values are printed to help
separate missing dispatch from a scene-value mismatch.

Additional value-only diagnostic hooks cover the earlier E3 Destroy function,
both Sequence normal destructors and the StageScene normal destructor. The
deleting destructor can invoke the normal destructor; their two events do not
mean two independent Stage deletions. Partial installation is rolled back.
Native functions still proceed immediately; these are diagnostic hooks, not a
reader-drain barrier. The first post-quiesce movement begin/end and dummy
rejection are retained, subsequent repetitions suppressed. Address reuse can
still make a later scene appear to match the earlier target; stop promptly.

The `quiesce` field is 0 for no attempt, 1 for a successful transition, 2 if
already quiescing, 3 for a contested CAS and 4 for an unexpected state or
epoch. For these entries, epoch/phase/readers are copied from the atomic
operation's observed word; the tick is sampled **after** that operation, not
at the exact CAS instant. Other entries use a separate snapshot. Successful
quiescing only rejects new dummy readers and does not drain an existing reader
or protect native object lifetimes. Ring overwrite, dropped records, thread
scheduling, unobserved destruction paths and individual parts lifetimes
remain separate limitations.

The static hook-coverage checker passes for these site addresses and the two
Nerve callback argument counts; it does not prove actual invocation, correct
return behavior, coverage of all paths, or TAS isolation. Full-code fingerprints
were verified against the local 1.0.0 binary, and the diagnostic build succeeded.
These changes require Yuzu validation before treating their events as observed.

### Yuzu observation after `623117b`

The user completed the requested stage transition and reported that the game
continued normally. The log reports session 1, `events=2756`, `dropped=0`,
`writers=0`, stopped; 2,672 repetitive events were suppressed. Hakoniwa Nerve
entry calls/matches were prepare `2/1` and delete `10/3` (matching by scene
pointer value only).

For scene value `21ac2ac030`, epoch 1, the retained events were:

| Record | Event | Thread token | Quiesce | Readers |
| --- | --- | --- | --- | --- |
| `#2747` | last dummy reader release | `84004200` | none | 0 |
| `#2748` | Hakoniwa Prepare | `84004200` | succeeded | 0 |
| `#2749` | Hakoniwa Delete state entry | `84004200` | already quiescing | 0 |
| `#2750` | Hakoniwa delete worker entry | `8400e200` | already quiescing | 0 |
| `#2751` | StageScene deleting destructor | `8400e200` | already quiescing | 0 |
| `#2752` | StageScene normal destructor | `8400e200` | already quiescing | 0 |
| `#2753`–`#2755` | movement begin, dummy rejection, movement end | `84004200` | none | 0 |

The first post-quiesce movement shown occurred about 4.18 seconds after the
deleting destructor entry and matched the old pointer value. Scene-address
reuse is possible; pointer equality does not establish the identity or epoch
of that later Scene. The Stage deleting and normal destructor entries can be
nested parts of one destruction. Thread tokens are TLS-derived, not OS thread
IDs. This run establishes that the corrected Hakoniwa hooks were reached and
the dummy counter was zero at the recorded points; it does not establish all
deletion paths, reader-drain guarantees, native parts lifetimes, or TAS
non-interference. The tick on a quiesce entry is sampled after the CAS.

### Static follow-up after `b8f7a27`: why pre-delete events were missing

[The G1b Nerve dispatch audit](TAS_OBSERVER_CAMERA_G1B_MISSING_PREDELETE_NERVE_DISPATCH_AUDIT.md) identifies a concrete hook-site mismatch: the Hakoniwa pre-delete hooks targeted standalone methods at `0x5119C4` and `0x511A60`, whereas the native Nerve vtables dispatch to independent inlined entries `0x511ABC` and `0x511AEC`. Those entries do not call the hooked standalone methods, and their ABI is different (`x1` points to the NerveKeeper holding the state pointer). The absence of the pre-delete records is therefore explained without assuming record drops or a scene pointer mismatch. The Yuzu run still does not demonstrate pre-worker quiescence; a corrected G1b hook and another value-only test are needed. This is static diagnosis only; no C++ hook change or additional Yuzu run is claimed here.

### Static continuation: Nerve owner and pending Scene movement

[Japanese G1b owner/scheduling audit](TAS_OBSERVER_CAMERA_G1B_NERVE_OWNER_PENDING_SCENE_AUDIT.md) confirms the NerveKeeper at `x1` owns the same delete-state object whose `+0x20` Scene pointer is read by the worker; `HakoniwaSequence::update` calls the 24-byte NerveExecutor at `Sequence+0x408` before base `Sequence::update`, but the delete-state is a separate 64-byte object stored at `Sequence+0xF0`. Thus this does **not** establish whether the delete-state Nerve runs before Scene movement. However, the latter can promote a pending Scene from `Sequence+0x80` into `+0x78` after the prepare Nerve cleared `+0x78`, then execute movement. The current filter suppresses **all** MovementBegin/End and DummyReject events after Quiescing, hiding whether such a post-quiesce movement occurred. The next value-only test should preserve the first post-quiesce movement and first rejection (or separate per-epoch counters), without restoring unlimited repetitive logs. The E3 `0x50D330` handler has a direct BL caller at `0x50D1EC`; the Hakoniwa Nerve mismatch does not by itself invalidate that E3 entry hook. This is static evidence, not a new Yuzu observation.

### Static continuation: Sequence Nerve to delete-state execution bridge

[Detailed ARM64/data audit](TAS_OBSERVER_CAMERA_HAKONIWA_DELETE_STATE_DISPATCH_BRIDGE_AUDIT.md) verifies that `HakoniwaSequence+0xF0` is registered against multiple Sequence Nerves at `0x50ED40/0x50ED58`. A selected Sequence state can execute through `0x95B1F0→0x959968` to the delete-state virtual method `0x9597D4`, which itself calls `0x9595D4` to run its Prepare/Delete Nerves. When invoked from base `Sequence::update`, this chain follows the conditional `Scene::movement` call in that base update. This does **not** conflate the distinct `Sequence+0x408` auxiliary NerveExecutor. Prepare uses state flag `+0x31` to choose either direct Delete Nerve or `0x511B4C→0x5119F0` intermediate wait; therefore the time to worker start cannot be assumed fixed. This is a newly established static route, not another Yuzu observation or a complete all-path lifetime guarantee.

### Static follow-up: the normal Hakoniwa prepare chooses the intermediate Nerve

[The branch/ready audit](TAS_OBSERVER_CAMERA_HAKONIWA_WAIT_NERVE_FLAG_READY_AUDIT.md) confirms that the Sequence-side initialization call at `0x510310` sets `w3=1`, stored at `state+0x31` by `0x5119BC`. Nine other direct B/BL callers of the same setter pass `w3=0`. Thus the ordinary `Sequence+0xF0` initialization selects intermediate Nerve `0x511B4C` after Prepare, absent an unverified later rewrite. This intermediate state still accesses `Scene+0xC0`, runs native game-side initialization/update work and tests readiness with `0x80C1BC`: a null `inner+0x68` counts as ready, or else `[inner+0x68]+0x40` must be nonzero. A null inner on the first step also jumps directly to Delete. Hence neither selecting the intermediate state nor observing a gap to the worker proves a fixed grace period or lifetime safety. Diagnostic G1b should continue to distinguish Quiescing from game-owned Scene usage.

### Static follow-up: the value 75 is not a guaranteed deletion grace period

The [wait-state audit](TAS_OBSERVER_CAMERA_HAKONIWA_WAIT_NERVE_FLAG_READY_AUDIT.md) additionally traced `state+0x34`: ordinary initialization passes either `0` or `75`, chosen in one branch via the byte bit at `[context+0x20]+0x9FE`. Once the intermediate Nerve reports ready, this field is passed from `0x511A38` through the Scene's `+0xC0`-owned processing chain into a set of native game-side calls. Its unit and full semantics remain unidentified, so neither the number `75` nor the observed approximately 623 ms between dummy release and deletion worker establishes a safe interval for native geometry borrowing. Observer Quiescing must not suppress the original game-side work.

### Static follow-up: E3 helper workers are not a deletion-start barrier

[Detailed E3 helper / return / early Nerve audit](TAS_OBSERVER_CAMERA_E3_HELPER_WORKERS_READY_RETURN_EARLY_GATE_AUDIT.md) independently verifies that `E3Sequence+0x1E0` holds a helper with two additional AsyncFunctorThread objects at helper offsets `+0x8/+0x10`. The E3 delete handler **starts the Stage deletion worker at `0x50D3B4` before checking the helper's two worker-finished flags at `0x50D3C4`**, so helper completion cannot be used as a safety barrier for native borrowed parts. A handler return value of false can also mean a null owned Scene or a null `Scene+0xC0`, not necessarily a completed delete worker. Its caller at `0x50D13C` may run game-side Scene-related work before reaching the current `0x50D330` diagnostic entry hook. Five E3 Nerve vtable entries share `0x50D13C`, therefore an earlier trace could be useful but unconditional Quiescing at that shared entry is not justified. No new Yuzu observation is claimed.

### Static E3 update: destroy-only Nerves and resource helper threads

[RTTI and worker audit](TAS_OBSERVER_CAMERA_E3_DESTROY_NERVE_RTTI_RESOURCE_WORKERS_AUDIT.md) verifies that all five vtable wrappers into 0x50D13C are E3SequenceNrvDestroyToReboot, DestroyToReset, DestroyToMiss, Destroy, DestroyToReload. This corrects the earlier possibility that non-destroy Nerves share this exact native entry. A **target Scene-matched, value-only G1b trace** there would run before 0x9D0F5C/0x80C130 game processing and earlier than the existing 0x50D330 hook. The helper+0x08 / +0x10 callbacks are 0x50A454 LoadHomeStageResourceThread and 0x50A618 WolrdResourceThread, associated with player/home-stage and WorldList resource names. Helper methods can restart workers after a previous finished state. No guarantee about native parts lifetime, callback transitive resource side effects or all destruction paths follows; no additional Yuzu run was performed.

### Static P0: Sequence destructor bypasses both Hakoniwa/E3 Nerve pre-delete hooks

[Independent native destructor audit](TAS_OBSERVER_CAMERA_SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT.md) establishes two further Scene deletion routes: E3Sequence::~ at `0x50AF7C` calls the Stage Scene's virtual deleting destructor from `0x50AFF8` when `E3+0xB0` is non-null; HakoniwaSequence::~ at `0x50E428` calls it from `0x50E4AC` when its `+0xB0` is non-null. Both can bypass earlier delete-state Nerve and async delete-worker entry hooks. Their vtable method/ deleting-destructor slots are independently verified. The E3 RTTI contains 15 named Nerves; five use early common `0x50D13C`, while a sixth destroy-named `DestroyToRebootEnd` dispatches to `0x50D3F0` with no direct `+0xB0` Scene destructor path in its audited body. All four entry families need to be distinct in a later value-only G1b trace; a Stage destructor entry alone is too late to guarantee a borrowed-pointer reader drain. No new Yuzu trace is implied.

### Static addition: per-Actor CollisionParts lifetime and G1b false-positive risks

[Actor/parts ARM64 audit](TAS_OBSERVER_CAMERA_ACTOR_COLLISION_PARTS_LIFETIME_GATE_AUDIT.md) proves that native Actor collision initialization allocates a 0x170-byte CollisionParts and stores it at LiveActor+0x80. LiveActor::makeActorDead at 0x90D6A8 calls invalidateCollisionPartsBySystem, which clears native parts validity and may unlink Octree membership; makeActorAlive at 0x90D53C validates the same slot. **A live Stage is not sufficient for a borrowed CollisionParts candidate to stay semantically valid**, independent of possible memory free.

[The cross-path acceptance matrix](TAS_OBSERVER_CAMERA_G1B_COVERAGE_ACCEPTANCE_MATRIX.md) additionally checks that today's Quiesce event does not record whether the CAS *succeeded* or the phase was already closed; trace state/tick are captured separately after that CAS, and Scene identity matches pointer VALUE only (ABA possible after heap reuse). The filter drops ALL post-Quiescing movement/reject events; the 128-record ring overwrites earlier events without incrementing `mDropped`. Thus `dropped=0` does not prove presence of a pre-delete event, and a Stage destructor record in Quiescing may mean it was the first code path to close the diagnostic. No new Yuzu result is implied.

### Static resolution: Scene+0xC0 is AudioDirector, not a native terrain barrier

[Native AudioDirector / SE stop audit](TAS_OBSERVER_CAMERA_AUDIO_FINALIZE_STOPALLSE_LIFETIME_AUDIT.md) establishes that the previously unidentified `Scene+0xC0` object is `al::AudioDirector`. The Hakoniwa wait Nerve, E3 delete handler, and both Sequence destructors call its `startFinalizeUnsafeModuleInParallelThread`, `updateFinalizeUnsafeModuleInParallelThread`, and `isFinalizedUnsafeModuleInParallelThread` methods. Their ready byte comes from `AudioDirector+0x68` (AudioEffectController) `+0x40` and tracks audio finalization only. The value `0/75` passed through delete-state field `+0x34` is an argument to `al::stopAllSe(Scene const*,unsigned int)` and downstream SE stop functions, **not a guaranteed time to borrow native terrain**. Independently confirmed 14 dynamic symbols, 35 instructions, and 21 B/BL destinations in the supplied NSO; no new Yuzu measurement.
