# Experimental replay format v1

Versions 1 and 2 do not represent sleeping: the CONFIG line has no sleep fields, decoded logs always have sleeping disabled, and `write` and `replay` reject a configuration with `sleep.enabled` set rather than silently dropping it. They also do not record the opt-in broadphase candidate filter: decoded logs always have it disabled, and `write` and `replay` reject a configuration with `broadphase.enabled` set. They also do not record the opt-in floor setting (`FloorConfiguration`): decoded logs always have the Y=0 floor enabled, and `write` and `replay` reject a configuration with `floor.enabled` set to false. The filter is intended to give results identical to brute force, but the format does not record which mode produced a log. Versions 1 and 2 do not represent static box additions, removals or snapshots. A world that has used boxes is outside this replay format, even after removal; recording only its sphere commands silently loses ID history and possibly contact effects. Do not use these recorders for such worlds. A future version must explicitly encode and validate box lifecycle and snapshots.

This host-side debugging format starts with a newly constructed empty `SimulationWorld` at tick zero and ID 1. It is not a checkpoint, installed API, untrusted-network protocol, or cross-build/platform determinism guarantee. Use the same executable build, floating-point environment and assets; format version alone does not establish build compatibility.

The input is ASCII tokens separated by whitespace, bounded to 1 MiB, 10,000 events, 4,096 bodies, and a capacity times event count of at most 1,000,000 snapshot slots. Integers are unsigned decimal; float fields are exactly eight hexadecimal digits encoding an IEEE-754 binary32 bit pattern (including signed zero), not locale-dependent decimal. Non-finite float values are rejected. The writer emits one event per line; the reader also accepts other whitespace and rejects trailing tokens. Version 1 schema:

```
PEC_REPLAY 1
CONFIG capacity timestep gravityX gravityY gravityZ iterations restitution threshold
EVENTS count
ADD tick expectedId posX posY posZ velX velY velZ radius static mass
REMOVE tick id expectedSuccess
VELOCITY tick id velX velY velZ expectedSuccess
STEP tick expectedSuccess
```

Each event has the tick immediately before its attempt; booleans are decimal 0 or 1. `ADD` expects zero on failure and the exact nonzero assigned world-local ID on success. Initial bodies are `ADD` events at tick zero. An event's tick must equal the actual current tick; a failed step does not advance it. The ordered event stream must include every attempted add and removal, including staging and rollback during chunk loading, so ID consumption and contact ordering are reproducible. Higher-level chunk names, assets, policies, and mappings are not encoded; a host must record their low-level consequences and separately associate the log with the correct build and content. Unsupported commands, including forces and teleports, require a future version or format extension.

Parsing and semantic validation run against a fresh private world. A malformed record, unsupported version, invalid configuration, unexpected result or ID, tick mismatch, trailing data, or truncation rejects the entire log and leaves the caller's output unchanged. Failed commands with finite but physically invalid parameters may be recorded when their expected failure is reproduced. Resource limits do not guarantee safety for hostile input; file I/O, durability, integrity checks, authentication, and concurrency are the caller's responsibility. The resulting world is not substituted into a live world. Same-build frame comparisons and command outcomes are useful diagnostics, not a guarantee of matching across different floating-point environments.

The optional example file helper uses exclusive creation, reads at most one byte beyond the limit, and rejects oversized input before parsing. It does not overwrite existing files or remove files automatically; a failed write or close can leave a partial file. It does not guarantee atomic publication, crash durability, integrity, or protection against hostile filesystem activity. Callers must manage cleanup and external synchronization. Memory allocation and other exceptional failures may propagate as exceptions rather than returning false.

## Version 2: guarded host decisions

Version 2 retains the version 1 configuration, limits, and event syntax and adds:

```
GUARD tick chunkId0 chunkId1 minimumX maximumX maximumDisplacement expectedOutcome
```

The three policy inputs use the same finite binary32 encoding. Outcomes are unsigned decimal: 0 = paused without a world step, 1 = stepped, 2 = attempted world step failed. Each event invokes the current `simulation_multi_chunk_guard` policy against a fresh private world and captures one post-event frame, including on pause. The two IDs designate the host's currently active static chunk bodies; replay constructs an ephemeral mapping owned by the private world and the guard checks it is active. The ordered ADD/REMOVE events record low-level staging, failures, rollback and replacement; authored chunks and high-level transaction decisions are not encoded. Version 1 remains readable and writable, but cannot contain GUARD events; version 2 is intentionally not readable by older readers.

A guard event can validly record a pause caused by an invalid, duplicate, stale, or non-static mapping; such an event does not establish that the referenced chunk was active. An expected stepped or step-failed outcome must match the policy's actual result. Guard failures are distinct from `STEP` events and do not imply that a world step was attempted.

Under the present guard assumptions, no ordinary short-run `StepFailed` fixture is known: accepted dynamics have zero gravity, finite bounded X endpoints, no floor contact, and pairwise disjoint X sweeps, so the usual integration overflow and contact failure paths are excluded. The world's tick-exhaustion check could fail a step at the maximum tick, but the replay event limit cannot reach it from tick zero. This reasoning is not a proof that every floating-point environment or future world implementation cannot fail; `StepFailed` remains a distinct validated outcome. Tests reject a falsely recorded failure for both a paused guard and a successful guarded step.

The recorder owns its log and must record every low-level command and guarded attempt in order, preserving pre-event ticks, exact inputs and expected outcomes. Validation reruns the policy and compares the recorded outcome; changed inputs that still produce the same outcome are not detectable, and no integrity or authenticity check is provided. In particular, IDs alone do not prove chunk provenance, loaded interval completeness, ownership or asset identity. Those remain trusted host responsibilities. Replay requires the same policy implementation, build, floating-point environment and content; version 2 is not a portable determinism guarantee. Invalid syntax, limits, tick or outcome mismatches reject the complete log without replacing the caller's output on ordinary failures. Version 2 does not represent every host operation or validate a general streaming transaction.

## Requirements for a future replay version and for checkpoints (item 161)

**Requirements only. Nothing in this section is implemented.** There is no version 3 reader or writer, no checkpoint format and no world API change. Versions 1 and 2 above are unchanged. Scope (maintainer decision, 2026-12-04): item 161 is scoped to requirements: document what the current replay formats support and what a future format must capture for the current world, and distinguish replay from a saved-state checkpoint. Implementing a new file format is deferred until a consumer needs it.

The statements below were checked against `experimental/SimulationWorld.h`, `experimental/SimulationWorld.cpp` and `examples/simulation_replay.cpp` on 2026-12-04 (HEAD d0fb9f1 plus the uncommitted Phase 17 work). Line numbers refer to that state and will drift; `R:` means `examples/simulation_replay.cpp`, `W.h:` and `W.cpp:` mean the two world files.

### Current support in versions 1 and 2

Each cell is "encoded", "rejected" (with where) or "not represented". The CONFIG line is written at R:165-167 and read at R:200-204; event records are written at R:169-181, read at R:207-231 and executed against a fresh private world at R:55-95. Unknown event names are rejected at R:229.

| World feature | v1 | v2 | Evidence |
|---|---|---|---|
| `capacity` | encoded (at most `maxBodies` = 4096, larger rejected at R:27) | encoded (same) | R:165, R:201; `test_simulation_replay_format` (`CONFIG 4097` rejected, tests/test_simulation_replay_format.cpp:83-85) |
| `fixedStepSeconds` | encoded (binary32 hex) | encoded | R:165, R:201, check R:27; round trip in `test_simulation_replay_format` (:48-52) |
| `gravity` | encoded | encoded | R:166, R:202, check R:30; `test_simulation_replay_format` |
| `contactIterations` | encoded (1 to 32) | encoded | R:167, R:202, check R:28 |
| `restitution` | encoded | encoded | R:167, R:202, check R:28-29 |
| `bounceThreshold` | encoded | encoded | R:167, R:203, check R:29 |
| `sleep.enabled` | rejected when true (R:20, used by `write`, `read` and `replay`) | rejected (same) | `test_simulation_sleeping` (tests/test_simulation_sleeping.cpp:271-294) |
| `sleep.linearSpeedThreshold` | not represented (decoded as the default 0; a non-default value with sleeping disabled is neither written nor rejected, and has no effect on results) | not represented | R:165-167, R:200-204 have no field; R:61 constructs the world without it |
| `sleep.requiredSteps` | not represented (decoded as the default 1; same note) | not represented | as above |
| `broadphase.enabled` | rejected when true (R:23) | rejected (same) | `test_simulation_broadphase_differential` (tests/test_simulation_broadphase_differential.cpp:271-288) |
| `floor.enabled` | rejected when false (R:26); decoded as true | rejected (same) | `test_simulation_floor_option` (tests/test_simulation_floor_option.cpp:139-162, both versions) |
| `addSphere` | encoded: `ADD` with the full `SphereBody` and the expected ID (0 on failure) | encoded | R:172-173, R:210-213, R:68-71; `test_simulation_replay_format` (failed add, ID history, :35-52), `test_simulation_replay_file` |
| `removeSphere` | encoded: `REMOVE` with expected success | encoded | R:174, R:214-216, R:73; `test_simulation_replay_format` (stale removal), `test_simulation_replay_file` |
| `setSphereVelocity` | encoded: `VELOCITY` with expected success | encoded | R:175, R:217-219, R:74; `test_simulation_player_replay` (tests/test_simulation_player_replay.cpp:26-31, success and stale failure); file round trip in CTest `simulation_player_scenario` |
| `applySphereImpulse` | not represented (no record type; R:229) | not represented | none in this format. `test_simulation_replay` and `test_simulation_replay_recovery` replay impulses with a test-local in-memory command list, not with this format |
| `applySphereForceForStep` | not represented | not represented | none |
| `setSpherePosition` | not represented | not represented | none in this format; `test_simulation_replay_recovery` uses a test-local command list |
| `addStaticBox` | not represented (the private replay world never holds a box; the recorders do not detect a box world, see the first paragraph of this file) | not represented | R:61, R:229 |
| `removeStaticBox` | not represented | not represented | R:229 |
| `step` | encoded: `STEP` with expected success; a failed step keeps the tick | encoded | R:176, R:220-222, R:75; `test_simulation_replay_format` (failed then successful step), `test_simulation_replay_recovery` (test-local) |
| `GUARD` (host policy, not a world method) | rejected (`replay` R:77; `read` accepts `GUARD` only for version 2, R:223) | encoded | R:177-179, R:223-228, R:76-83; `test_simulation_guard_replay_format` (:22, :50, :58) |
| Queries and other `const` methods (`getSphere`, `copySpheres`, `getStaticBox`, `copyStaticBoxes`, `querySphere`, `queryAabb`, `queryBoxesSphere`, `queryBoxesAabb`, `querySpherePairs`, the segment queries, `isSphereSleeping`, `configuration`, `bodyCount`, `stepCount`) | not recorded, because they do not mutate the world; each frame stores a `copySpheres` snapshot after every event (R:86-91) | not recorded (same) | W.h:119-146, 152-156 are `const` |
| Box snapshots in frames | not represented (frames hold spheres only) | not represented | R:86-91 |
| Build identity | not represented (the caller must associate the log with a build, second paragraph of this file) | not represented | R:165-168 write only the version, CONFIG and events |

Notes from checking the code:

- `test_simulation_replay` and `test_simulation_replay_recovery` do not read or write this format. They run their own in-memory command lists (adds, impulses, positions, velocities, removals and steps) twice in one process and compare frames. They show same-build, in-process reproducibility of those commands, not that versions 1 or 2 can carry them.
- `applySphereForceForStep` does not store a pending force. It adds `force * fixedStepSeconds / mass` to the velocity at once (W.cpp:662-679); nothing is queued or repeated.
- Spheres and boxes share one ID counter, `nextId_` (W.h:210; `addSphere` W.cpp:292-296; `addStaticBox` W.cpp:300-318), and one capacity: both adds fail when `bodies_.size() + boxes_.size()` reaches `capacity`.

### Requirements for a future replay version

Each requirement is a testable "must" for a future version that covers the current world.

1. **Complete configuration.** The format must encode every `WorldConfiguration` field: `capacity`, `fixedStepSeconds`, `gravity` (3 values), `contactIterations`, `restitution`, `bounceThreshold`, `sleep.enabled`, `sleep.linearSpeedThreshold`, `sleep.requiredSteps`, `broadphase.enabled` and `floor.enabled`. Replay must construct its private world with all nine constructor arguments. A configuration that the world constructor rejects (it throws `std::invalid_argument`, W.cpp:201-208) must be rejected by validation before construction, so `read`, `write` and `replay` return false instead of throwing. Test: a round trip with a non-default value in each field, and one rejection per invalid value.
2. **Broadphase mode.** The log must record the mode that produced it, and replay must use that mode. Replaying a broadphase log with brute force (or the reverse) is allowed only as an explicit, checked comparison that reports the first differing frame. Equality between the two modes is intended and tested on fixtures (`test_simulation_broadphase_differential`, `test_simulation_box_broadphase_differential`), not proven, so it must never be assumed.
3. **Static boxes.** The format must encode `addStaticBox` (minimum, maximum and the expected ID, 0 on failure) and `removeStaticBox` (ID and expected success). Each frame must include the box snapshot in `copyStaticBoxes` insertion order next to the sphere snapshot. Test: adding, removing and re-adding boxes reproduces IDs and frames.
4. **One ordered event stream.** Because spheres and boxes share `nextId_` and the capacity, sphere and box commands must be recorded in one ordered stream. Separate per-kind streams cannot reproduce IDs or capacity failures. Test: interleaved sphere and box adds and removals, including a capacity failure, reproduce every expected ID.
5. **Every mutating public method.** From `experimental/SimulationWorld.h` (the constructor is covered by requirement 1; copy and move are deleted; every other public method is `const` and is not recorded), the format must record these inputs and the expected result, including failed attempts:
   - `addSphere(const SphereBody&)`: position, velocity, radius, `isStatic`, mass; expected ID, or 0 when the body is invalid, the capacity is full or IDs are exhausted.
   - `addStaticBox(const StaticBox&)`: minimum and maximum; expected ID, or 0 for a non-finite value, a minimum not below the maximum on any axis, a full capacity or exhausted IDs.
   - `removeStaticBox(BodyId)`: ID; expected bool.
   - `removeSphere(BodyId)`: ID; expected bool.
   - `setSphereVelocity(BodyId, velocity)`: ID and velocity; expected bool (false for non-finite input, an unknown ID or a static sphere).
   - `applySphereImpulse(BodyId, impulse)`: ID and impulse; expected bool (false for non-finite input, an unknown ID, a static sphere, or a result outside the finite float range).
   - `applySphereForceForStep(BodyId, force)`: ID and force; expected bool (same failure classes as the impulse).
   - `setSpherePosition(BodyId, position)`: ID and position; expected bool (false for non-finite input or an unknown ID; static spheres can be moved).
   - `step()`: expected bool.

   A failed attempt must be recorded and its failure reproduced. Today a failed command changes nothing (no ID is consumed and nothing wakes), but replay must check the recorded result rather than rely on that.
6. **Order and tick.** Every event must carry the tick before its attempt (`stepCount()`), and replay must reject an event whose tick differs from the private world's tick. A failed step does not advance the tick. The order of commands within a tick must be kept, because it decides IDs, insertion order (and therefore contact resolution order) and, with sleeping enabled, which bodies are woken.
7. **Forces and impulses.** `applySphereForceForStep` and `applySphereImpulse` must be recorded as their own events with their original inputs, not converted to `VELOCITY` records, because the world computes the new velocity in double from the original input and rounds once (W.cpp:643-679). A force affects only the next step, through the velocity it sets at the time of the call; the format must not model it as a persistent force.
8. **Sleeping is derived state.** Replay must reproduce sleeping by replaying the configuration and the commands; it must never inject a sleeping flag. A log may optionally hold the per-sphere `isSphereSleeping` flags after each step for validation, and a mismatch must be reported as a divergence at that event. The quiet-step counter is not publicly readable, so it can only be validated indirectly.
9. **Exact encoding.** Every float must be stored as its exact IEEE-754 binary32 bit pattern (as in versions 1 and 2: eight hexadecimal digits, signed zero kept, non-finite values rejected); integers as unsigned decimal; booleans as 0 or 1; parsing must not depend on the locale.
10. **Optional per-step state hash.** A log may hold a hash per frame over the sphere snapshots (ID and the bit patterns of position, velocity, radius, mass, plus `isStatic`, in `copySpheres` order), the box snapshots, the tick and, when sleeping is enabled, the sleeping flags. Replay must report the first event index and tick at which the recorded and replayed values differ, then reject the log without changing the caller's output (as versions 1 and 2 do). Storing full frames instead of hashes is an option; see "Open for maintainer decision" below.
11. **Limits.** The format must state and test its bounds (bytes, events, bodies, and capacity times events) as versions 1 and 2 do. The body limit applies to spheres and boxes together, because they share the capacity.
12. **Versioning.** A new version number must be used. Versions 1 and 2 must stay readable and writable with their current meaning and rejection rules (including the rejections above), and readers of versions 1 and 2 already reject an unknown version (R:200). If `GUARD` is kept, it must keep its version 2 meaning.

### Dynamic boxes (Milestone M4a crates)

Added 2026-12-05 with the M4a crate (`DynamicBoxBody`, `addDynamicBox`, `removeDynamicBox` in `experimental/SimulationWorld.h`; semantics in `experimental/README.md`, "Dynamic boxes (M4a, experimental)"). **Requirements only; versions 1 and 2 are unchanged and nothing below is implemented.**

- **Versions 1 and 2 cannot represent a world that has used crates.** They have no record for `addDynamicBox` or `removeDynamicBox`, their frames hold spheres only, and their private replay world never holds a crate. A crate also consumes an ID from the shared `nextId_` and a slot of the shared capacity, so even the sphere IDs of such a world cannot be reproduced from a v1 or v2 log. As for static boxes, the recorders do not detect a crate world; the caller must not record one in these versions.
- **Requirement 13, crate events.** A future format must record `addDynamicBox(const DynamicBoxBody&)` with position, orientation (w, x, y, z), velocity, angular velocity, half extents and mass, and the expected ID, or 0 when the world refuses it (a non-finite value, mass <= 0, a half extent <= 0, unequal half extents, an orientation whose length differs from 1 by more than 1e-4, nonzero world gravity, a full capacity or exhausted IDs); and `removeDynamicBox(BodyId)` with the ID and the expected bool. Both belong in the one ordered event stream of requirement 4, because crates share `nextId_` and the capacity with spheres and static boxes. Replay must pass the recorded orientation as given: the world normalizes it on insertion, so recording the stored (normalized) value instead of the input would change the stored bits.
- **Requirement 14, crate state in frames and hashes.** Each frame must include the crate snapshot in `copyDynamicBoxes` insertion order (ID and the bit patterns of position, orientation, velocity, angular velocity, half extents and mass) next to the sphere and box snapshots, and the optional per-step hash of requirement 10 must cover the same crate fields. Test: a log with a crate struck off-center by a sphere reproduces every frame, including the crate's spin.
- **Checkpoints.** Crate values and insertion order are readable (`copyDynamicBoxes`) and settable by `addDynamicBox` in order, but crate IDs, like sphere and box IDs, cannot be chosen; the conclusion under "Replay versus checkpoint" is unchanged. Crates have no sleep state in this batch.

### Build identity

To claim same-build replay, a log must record: the source revision and a dirty flag (uncommitted changes present); the compiler and its version (for example MSVC cl 19.51.36260); the target architecture (for example x64); the build type and the floating-point flags (for example `/fp` mode, `/arch` and floating-point contraction); the world and format version; and hashes of every loaded asset (for example `assets/street/*.glb`) and other host content. A mismatch between the log and the replaying build must be reported, never silently accepted. Whether a mismatch then stops replay or only warns is an open point (below).

Cross-platform and cross-compiler determinism are not claimed. This is the open determinism point under roadmap item 158; build identity only makes a same-build claim checkable.

### Replay versus checkpoint

- **Replay:** a newly constructed world at tick 0 (next ID 1, no bodies) plus the complete ordered command stream. Versions 1 and 2 are replays.
- **Checkpoint:** the saved world state at tick T, from which a world can resume and continue as the original would have.

World state a checkpoint needs, with the private member it lives in and whether today's public API can read it and set it:

| State | Private member | Read | Set |
|---|---|---|---|
| Configuration | `capacity_`, `fixedStepSeconds_`, `gravity_`, `contactIterations_`, `restitution_`, `bounceThreshold_`, `sleep_`, `broadphase_`, `floor_` | yes, `configuration()` | only at construction (constructor arguments), which is enough for a new world |
| Spheres: body values and insertion order | `bodies_` (`Entry::body`) | yes, `copySpheres` (insertion order) | yes, by `addSphere` in order |
| Sphere IDs | `bodies_` (`Entry::id`) | yes, `copySpheres` | no: `addSphere` always assigns `nextId_` |
| Sphere sleeping flag | `bodies_` (`Entry::sleep.sleeping`) | yes, `isSphereSleeping` | no |
| Sphere quiet-step count | `bodies_` (`Entry::sleep.quietSteps`) | no | no |
| Boxes: values and insertion order | `boxes_` (`BoxEntry::box`) | yes, `copyStaticBoxes` | yes, by `addStaticBox` in order |
| Box IDs | `boxes_` (`BoxEntry::id`) | yes, `copyStaticBoxes` | no: `addStaticBox` always assigns `nextId_` |
| Next ID (shared by spheres and boxes) | `nextId_` | no (only seen as the result of the next successful add) | no (advanced only by successful adds) |
| Tick | `stepCount_` | yes, `stepCount()` | no (advanced only by a successful `step`) |
| Broadphase box index | `boxSweep_`, `boxSweepWidth_` | no | not needed: derived from `boxes_` by `addStaticBox` and `removeStaticBox` |
| Per-step scratch | `staged_`, `stagedSleep_`, `wakeQueue_`, `sweep_`, `passStart_`, `candidates_` | no | not needed: cleared and rebuilt during each command or step |
| Pending forces | none (forces change the velocity at once, W.cpp:662-679) | n/a | n/a |

Conclusion: a checkpoint cannot be rebuilt with today's public API. IDs cannot be chosen, the next ID cannot be read or set, the tick cannot be set, and the sleeping flag and quiet-step count cannot be set. Workarounds such as adding and removing filler bodies to advance the ID counter, or stepping an empty world T times, cost time proportional to the ID gap or to T, still need the unreadable next ID, and cannot restore sleep state, so they do not give an exact checkpoint. **A checkpoint needs a world API change.** This is recorded under "Open for maintainer decision"; no such API is proposed or added here.

### Deferred work

Not implemented: a version 3 reader or writer, box or sleep or broadphase or floor or force or impulse or teleport records, per-step hashes, build identity records, and any checkpoint format. Implementation waits for a named consumer, for example recording the street demo (a box world with the floor disabled and gravity, which versions 1 and 2 reject or cannot represent) or attaching a reproduction to a bug report.

The first consumer must supply: the world configuration it uses and which features it needs (boxes, sleeping, broadphase, floor setting, forces, impulses, teleports, guards); where its mutating calls are recorded (one recorder that sees every mutating call in order); whether it needs replay from tick 0 or resume from a checkpoint (the latter needs the world API change above); the build identity sources it can provide and the assets to hash; its expected log length against the limits; the validation it needs (full frames, per-step hash, or end state only); and a fixture whose round trip is tested in CTest.

### Open for maintainer decision

- A checkpoint needs a world API change (see "Replay versus checkpoint").
- Validation data in a future version: full frames, a per-step hash (and which hash), or both.
- Build identity mismatch: refuse to replay, or report and continue as a diagnostic.
