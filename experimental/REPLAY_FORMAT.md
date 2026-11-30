# Experimental replay format v1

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
