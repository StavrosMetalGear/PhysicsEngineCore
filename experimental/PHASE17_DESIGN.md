# Phase 17 design decisions

This document records the Phase 17 contract for the experimental `SimulationWorld`
(`experimental/SimulationWorld.{h,cpp}`, build-tree-only target `phase17_simulation_world`).
It covers roadmap items 154 (ownership boundaries), 155 (first runtime target), 157
(units and stability limits), the opt-in sleeping added for item 160 and the opt-in
broadphase candidate filter added for item 159. It describes the
code as it is. The world is a prototype, not an
installed API, and makes no production-readiness or cross-platform determinism claim.
Detailed semantics and limits of each operation are in [README.md](README.md).

## Ownership boundaries

**`SimulationWorld` owns:**

- Copies of every body added to it: `SphereBody` values (`addSphere`) and `StaticBox` values
  (`addStaticBox`). Callers never hold pointers or references into world storage; reads go
  through copying calls (`getSphere`, `copySpheres`, `getStaticBox`, `copyStaticBoxes`).
- The world-local `BodyId` sequence. IDs are 64-bit, start at 1, increase monotonically, are
  shared by spheres and boxes, are never reused within a world, and `0` (`invalidBodyId`)
  signals failure. IDs are plain numbers, not tagged with their world.
- Its configuration, fixed at construction and returned by `configuration()`: capacity,
  fixed timestep, gravity, contact iterations (1..32), restitution, bounce threshold and
  the opt-in sleep configuration (see "Sleeping (opt-in)") and the opt-in broadphase
  configuration (see "Broadphase candidate filtering (opt-in)").
- Capacity reserved on construction (spheres plus boxes share one capacity), the internal
  staging buffer used by `step`, the `stepCount` tick counter and, when sleeping is
  enabled, each sphere's sleep state and, when broadphase filtering is enabled, the
  candidate buffers rebuilt in every pair pass.
- The implicit infinite static floor plane at Y=0.

The world is neither copyable nor movable, so its identifier history cannot be replaced
by assignment.

**The host owns** everything else, including:

- The frame loop: wall-clock time, the accumulator, how many fixed steps to run per frame,
  backlog clamping, and interpolation between copied snapshots for rendering.
- The mapping between its own objects (players, chunks, authored assets, other worlds) and
  world-local `BodyId`s, including which world an ID belongs to.
- When commands (`setSphereVelocity`, `applySphereImpulse`, `applySphereForceForStep`,
  `setSpherePosition`, adds and removals) are issued. All commands are applied immediately
  between steps; mutation during `step` and concurrent access are unsupported.
- Streaming and area policies, guards, replay recording and files, rendering, input,
  gameplay, audio, networking and asset loading. Examples of these live in `examples/*.h`
  as host-side policies, not world APIs.
- Recovery decisions after a failed command or failed step.

**There is no ECS.** There are no entities with attachable components and no
registrable systems. A body is exactly a world-local `BodyId` plus either `SphereBody`
data (position, velocity, radius, `isStatic`, mass) or `StaticBox` data (minimum and
maximum corners). Body type is fixed at creation.

**"Systems" are the fixed phases of `SimulationWorld::step()`**, in this order (see
`experimental/SimulationWorld.cpp`):

1. **Integrate.** Every sphere is copied, in sphere insertion order, into the staging
   buffer. Dynamic spheres get semi-implicit Euler (velocity += gravity·dt, then
   position += velocity·dt) followed by the floor projection; static spheres are copied
   unchanged. A non-finite result fails the step. With sleeping enabled, sleeping spheres
   are copied unchanged instead of integrated.
2. Repeat `contactIterations` times:
   1. **Pair contacts.** Sphere pairs in nested insertion order (`first < second`),
      including touching pairs; static-static pairs are skipped. With broadphase
      filtering enabled, only candidate pairs are visited, still in this order; pairs
      that are skipped do not overlap and would be no-ops.
   2. **Box contacts.** For each staged sphere in insertion order, each static box in box
      insertion order.
   3. **Floor.** Each dynamic sphere at or below its radius is projected to Y=radius and
      its downward velocity removed or reflected.
3. **Sleep update** (only when sleeping is enabled): quiet-step counters and sleep
   transitions are computed on the staged state.
4. **Commit.** Only if every phase succeeded, staged spheres (and sleep states) are written back and
   `stepCount` increments. Any failure leaves bodies and `stepCount` unchanged
   (earlier successful commands are not undone).

Corrections are applied to the staged bodies in place, so a correction can create or
remove contacts that later pairs in the same pass observe.

## First runtime target

The chosen first runtime is **rigid spheres (static or dynamic) plus immutable,
axis-aligned static boxes (AABBs), above an infinite static floor at Y=0**, advanced with
a fixed timestep and discrete contact detection. This keeps the contact set to three
well-defined cases (sphere-sphere, sphere-box, sphere-floor) that the existing tests can
check exactly.

Unsupported combinations, stated explicitly:

- Rotation, angular velocity, torque and inertia (spheres are translational only).
- Friction (tangential velocity is unchanged by every contact).
- Box-box contacts; boxes never respond to each other, to static spheres or to the floor.
- Moving, kinematic, rotated or scaled boxes (boxes are immutable after creation).
- Meshes, convex hulls, capsules, terrain or any other shape.
- Continuous collision detection (CCD): detection is discrete and fast spheres can tunnel.
- Per-body restitution, persistent force accumulation, broadphase filtering for sphere-box
  contacts, and threading. Sphere-sphere broadphase filtering exists only as the opt-in
  mechanism described in "Broadphase candidate filtering (opt-in)".
  Sleeping exists only as the opt-in, limited mechanism described in "Sleeping (opt-in)".

Evidence (CTest names, all run against `phase17_simulation_world`):

- `test_simulation_world`: construction validation, ID allocation, capacity, gravity
  stepping and step counting for spheres.
- `test_simulation_contacts`: oblique dynamic-dynamic and dynamic-static sphere contacts,
  and that a later contact overflow fails the step without committing.
- `test_simulation_static_box`: static box lifecycle, shared IDs and capacity with spheres,
  face/edge/corner sphere-box contacts and no ID reuse.
- `test_simulation_pair_order`: a correction in the first pair creates a later contact that
  is resolved within the same pass, in nested insertion order.
- `test_simulation_mass`: unequal-mass sphere collision conserves linear momentum, and
  static spheres act as infinite mass.

## Units, conventions and stability limits

Roadmap item 157. These are the conventions the code already uses; the stability bound
below is **guidance, not enforcement**. The world does not check it, and no step fails
because of it.

- **Units:** meters, seconds and kilograms. Velocity is m/s, gravity is m/s², impulse is
  kg·m/s and force is N. Mass divides impulses and one-step forces and weights contact
  corrections; static spheres act as infinite mass.
- **Axes:** right-handed, Y up. The floor is the plane Y=0 and bodies stay at Y ≥ radius.
- **Timestep:** each `step` advances exactly one fixed `fixedStepSeconds` interval. The
  host owns the accumulator and interpolation.
- **Integration:** semi-implicit (symplectic) Euler, in this order for each dynamic
  sphere: velocity += gravity·dt, **then**
  position += velocity·dt using the updated velocity. Contacts are then resolved on the
  new positions (see "Systems" above). Impulse and one-step force commands change
  velocity immediately when issued (Δv = J/m and Δv = F·dt/m), before the next step.

**Stability guidance bound.** Contact detection is discrete: the world sees only the
position at the end of each step. Keep the per-step displacement `|v|·dt` of every dynamic
sphere at or below the **smallest radius of the bodies it may collide with**; otherwise
tunneling (passing through without any contact) is possible.

- Why this bound: starting from a separated position, a sphere that moves at most the
  smallest radius per step cannot carry its center past the far side of a static sphere,
  past the near face of a static box, or below the floor, so the overlap it ends the step
  in is resolved toward the side it came from.
- For two dynamic spheres the relevant quantity is their **relative** displacement per
  step; the bound per body keeps that at or below the sum of the radii, which prevents
  crossing but can reach coincident centers, where the contact normal falls back to +X.
  Keep relative displacement below the smallest radius when that matters.
- The floor is a half-space projection (`Y ≤ radius` is clamped), so a sphere cannot pass
  below the floor regardless of speed; the bound matters for spheres and boxes.
- The bound says nothing about stacks, multi-contact convergence, precision at large
  coordinates or accumulated energy; see the limits in [README.md](README.md).

Evidence: CTest `test_simulation_stability` (`tests/test_simulation_stability.cpp`). At
`dt = 1/60 s` and `dt = 0.125 s`, a sphere moving at exactly `radius / dt` toward a static
sphere, a thin (0.05 m) static box and the floor, from 16 different start offsets, never
ends a step on or past the obstacle and finishes in resting contact with zero normal
velocity. The same test shows the limit: a sphere moving 2.5 times the combined radii per
step passes through a static sphere with no contact response (expected tunneling).

## Sleeping (opt-in)

Roadmap item 160. Sleeping is **disabled by default**. A disabled world tracks no sleep
state, takes the same code path as before and produces identical step results; every
pre-existing test runs with sleeping disabled.

**Configuration.** `SleepConfiguration{enabled, linearSpeedThreshold, requiredSteps}` is
the optional last constructor argument and is returned in `configuration().sleep`. It
cannot be changed after construction. The threshold (m/s) must be finite and nonnegative
and `requiredSteps` at least 1, even when `enabled` is false; otherwise the constructor
throws `std::invalid_argument`.

**Falling asleep.** After each successful step, every awake dynamic sphere whose linear
speed `|v|` (end-of-step velocity) is at or below the threshold increments a quiet-step
counter; a faster sphere resets it to zero. When the counter reaches `requiredSteps` the
sphere sleeps and its velocity is set to exactly zero. Static spheres never sleep.
`isSphereSleeping(id, sleeping)` reports the state and returns false for an unknown ID.

**While asleep** a sphere is not integrated (no gravity, no movement), is skipped by the
box and floor phases and by pairs whose other sphere is static or also asleep. Queries,
snapshots and `stepCount` behave as for any other sphere.

**Wake triggers.** A woken sphere's counter restarts from zero.

- A successful `setSphereVelocity`, `applySphereImpulse`, `applySphereForceForStep` or
  `setSpherePosition` on the sphere (failed commands do not wake). Any value, including
  zero velocity, wakes it.
- Contact during a step with an awake dynamic sphere: when that pair overlaps (the same
  touching test the contact phase uses), the sleeper wakes and the pair is resolved
  normally in the same pass. A sphere woken this way was not integrated in that step and
  does not count that step as quiet.
- Structural changes: removing a static box or any sphere, adding a box or sphere, or
  moving any sphere with `setSpherePosition` (old and new position) wakes every sleeping
  sphere that touches the changed geometry. "Touching" here allows a margin of 1% of the
  sleeper's radius, because resting contacts are separated only by float rounding.
- Command and structural wakes propagate: each sphere woken this way also wakes sleeping
  spheres touching it, transitively (a bounded breadth-first pass with a queue reserved at
  construction, so it does not allocate).

**Transactions and determinism.** Sleep state is staged with the bodies: a failed step
leaves sleep states and quiet counters unchanged. Two worlds given the same command
sequence in the same build produce identical snapshots and sleep states (tested); this is
not a cross-platform determinism claim.

**Limits.**

- Sleeping is a per-body speed heuristic, not island-based sleeping and **not a stability
  guarantee for stacks**. A stack only falls asleep if every member stays quiet; contact
  wakes during a step use the exact overlap test, so wake propagation through resting
  contacts inside a step depends on rounding.
- Removing support under a sleeper wakes it only if the removed body touches it within the
  margin; there is no general check that a sleeper is still supported.
- There is no angular velocity, energy or acceleration criterion and no per-body control
  or forced sleep.
- Replay formats v1 and v2 have no sleep fields: `simulation_replay::write` and `replay`
  reject a configuration with sleeping enabled (so `simulation_player::Recording::save` fails rather than
  dropping the setting), `read` always decodes sleeping as disabled, and v1 and v2 logs
  continue to load unchanged.

Evidence: CTest `test_simulation_sleeping` (`tests/test_simulation_sleeping.cpp`):
configuration validation, falling asleep on the floor after exactly `requiredSteps`,
threshold boundary, each command wake trigger, contact wake by an awake sphere, static
contact leaving a sleeper asleep, removal of a supporting box and static sphere, removing
a sleeping sphere, removal during iteration over a `copySpheres` snapshot while others
sleep, a failed step leaving sleep state and counters unchanged, two-world determinism,
and replay rejection with v1/v2 still loading.

## Broadphase candidate filtering (opt-in)

Roadmap item 159. `BroadphaseConfiguration{enabled}` is the optional last constructor
argument and is returned as `WorldConfiguration::broadphase`. It is **disabled by
default**; the brute-force nested loop stays the default and the reference
implementation.

When enabled, only the sphere-sphere pair phase changes:

- At the start of every pair pass (once per contact iteration), each staged sphere gets
  axis-aligned bounds computed in double and widened outward by 2^-20 of
  |center| + radius per axis. Entries are sorted by minimum X, ties by index, and swept.
- Entries are the spheres' current indices in insertion-ordered storage. World-local
  `BodyId`s are not changed or remapped; the filter never sees them.
- Candidates for each `first` sphere are visited in ascending index order and go through
  the same sleep handling and the same exact predicate and response (`resolveContact`)
  as brute force.
- **Contacts created within the pass:** each gather is widened by the largest per-axis
  displacement of any sphere since the pass started. When resolving a pair moves `first`,
  that row's remaining candidates are gathered again from its new position. Together these
  make every pair that overlaps when the brute-force loop reaches it a candidate.
- Sphere-box contacts, the floor, integration, sleep updates and commit are unchanged.
- Buffers are reserved for the world capacity at construction; no steady-state
  `operator new` calls were measured (see `PERFORMANCE_BASELINE.md`).

Limits:

- Equality with brute force is shown by tests on specific scenes with this compiler and
  machine. It is not a proof for all inputs, and it is not a cross-platform determinism claim.
- `include/physics/Broadphase.h` is not used directly. It allocates on every call, uses
  `int` IDs and unwidened float bounds, and returns a pair list frozen at call time. The
  world uses the same sort-and-sweep approach internally.
- Dense clusters or large corrections widen every gather, so the worst case approaches
  brute force plus overhead. Speedups are workload-dependent.
- Not continuous collision detection; the stability limit above is unchanged.
- Replay v1 and v2 do not record the setting; `write` and `replay` reject a
  broadphase-enabled configuration, and `read` always decodes it as disabled.

Evidence: CTest `test_simulation_broadphase_differential`
(`tests/test_simulation_broadphase_differential.cpp`) compares the two paths with exact
bitwise equality of every sphere, sleep state and `stepCount` after every step. It runs
the `test_simulation_pair_order` scene, one scene that needs the row re-gather, one scene
that needs the displacement widening, and four seeded scenes of 64 to 128 spheres for 200
to 300 steps. These cover mixed radii and masses, static spheres and boxes, eight
iterations, sleeping with host commands between steps, and bodies near 1e5 m. The test
also checks replay rejection. Disabling either the re-gather or the widening makes the test fail.
`simulation_world_benchmark` runs every workload in both modes and fails if their final
checksums differ.

## Floor setting (opt-in)

Phase 23 Milestone M1. `FloorConfiguration{enabled}` is the optional last constructor
argument (after `BroadphaseConfiguration`) and is returned as `WorldConfiguration::floor`.
It is **enabled by default**: the infinite Y=0 floor plane listed under world-owned state
above is unchanged unless a host opts out.

With `enabled = false`:

- Integration (`advance`) does not clamp a sphere to `y = radius` and does not reflect or
  zero its downward velocity.
- The per-iteration floor pass after the box contacts is skipped.
- `queryFloorSegment` succeeds with `hit = false` for any finite segment;
  `querySceneSegment` and `queryFullSceneSegment` never report `Floor`, but still report
  spheres and boxes.
- Sphere-sphere contacts, sphere-box contacts, sleeping and the broadphase are unchanged.

Limits:

- There is no kill plane. Unsupported dynamic spheres fall forever until their state is
  no longer finite and `step` fails; the host must remove or respawn them.
- Replay v1 and v2 do not record the setting; `write` and `replay` reject a
  floor-disabled configuration, and `read` always decodes the floor as enabled.

Evidence: CTest `test_simulation_floor_option` (default reported enabled, a floor-disabled
sphere falls below Y=0, a floor-disabled sphere rests on a static box, segment queries,
replay rejection) and CTest `test_street_segment`, which loads the Blender-authored street
segment and checks that the disabled floor is what lets a sphere beyond the road fall.
The asset convention is documented in [assets/street/README.md](../assets/street/README.md).

## Deferred domains

Particles, fluids and mixed-domain coupling (electrodynamics, quantum, thermodynamics,
fluid dynamics, nuclear, optics, solid state and classical-mechanics sibling libraries)
are **not implemented** in the world. No sibling library is linked into or coupled with
`phase17_simulation_world`. The requirements a future adapter must meet (host-owned
handles and ID mapping, explicit units, fixed-tick scheduling, staged commit and
rollback across all participating states) are recorded in the
"Future domain integration boundary" section of [README.md](README.md#future-domain-integration-boundary)
and are not duplicated here.
