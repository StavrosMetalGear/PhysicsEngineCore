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
