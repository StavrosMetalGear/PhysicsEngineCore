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
   2b. **Crate contacts** (M4a; only when the world has a dynamic box). For each staged
      sphere in insertion order, each crate in insertion order (see "Dynamic boxes (M4a,
      experimental)").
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
- Per-body restitution, persistent force accumulation, and threading. Broadphase
  filtering (sphere-sphere and sphere-box) exists only as the opt-in mechanism described
  in "Broadphase candidate filtering (opt-in)".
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

When enabled, the sphere-sphere pair phase and (since story P17C-002) the sphere-box
phase change; see "Shared collision helpers in step()" below for the sphere-box pass:

- At the start of every pair pass (once per contact iteration), each staged sphere gets
  axis-aligned bounds computed in double and widened outward by 2^-20 of
  |center| + radius per axis, then rounded outward to float (P17C-002) so the candidate
  overlap test can use the shared `AABB::intersects`. Entries are sorted by minimum X,
  ties by index, and swept.
- Entries are the spheres' current indices in insertion-ordered storage. World-local
  `BodyId`s are not changed or remapped; the filter never sees them.
- Candidates for each `first` sphere are visited in ascending index order and go through
  the same sleep handling and the same exact predicate and response (`resolveContact`)
  as brute force.
- **Contacts created within the pass:** each gather is widened by the largest per-axis
  displacement of any sphere since the pass started. When resolving a pair moves `first`,
  that row's remaining candidates are gathered again from its new position. Together these
  make every pair that overlaps when the brute-force loop reaches it a candidate.
- The floor, integration, sleep updates and commit are unchanged.
- Buffers are reserved for the world capacity at construction; no steady-state
  `operator new` calls were measured (see `PERFORMANCE_BASELINE.md`).

Limits:

- Equality with brute force is shown by tests on specific scenes with this compiler and
  machine. It is not a proof for all inputs, and it is not a cross-platform determinism claim.
- `include/physics/Broadphase.h` is not used directly. It allocates on every call, uses
  `int` IDs and unwidened float bounds, and returns a pair list frozen at call time. The
  world uses the same sort-and-sweep approach internally (see "Shared collision helpers
  in step()" for the evidence).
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

## Collision paths and shared primitives

Roadmap items 158 and 159 (collision closure, story P17C-001). This section maps the
world's contact code as it is at commit d0fb9f1 and records what each shared
`include/physics` helper provides. Line numbers refer to that revision. It changes no
code; later changes to the step must keep the default results recorded by
`test_simulation_collision_golden`.

### Step phases, in order

`SimulationWorld::step()` (`experimental/SimulationWorld.cpp:778-852`):

1. **Integrate and floor clamp.** Every sphere is copied to `staged_`. Sleeping spheres
   (sleep enabled) are copied unchanged (line 786); others go through `advance`
   (lines 651-666): semi-implicit Euler in float, then, when the floor is enabled, the
   Y=0 clamp with restitution and bounce threshold. `advance` returns static spheres
   unchanged (line 654).
2. **Contact iterations** (`contactIterations` times, lines 791-825), each in this order:
   1. **Sphere-sphere pass.**
      - Default (broadphase off): the inline brute-force nested loop over
        `first < second` in insertion order (lines 796-810). With sleep enabled, a pair
        of two sleepers is skipped; a pair with one sleeper is skipped if the awake
        sphere is static or `spheresOverlap` (lines 40-49) is false, otherwise the
        sleeper is woken. Then `resolveContact` (lines 75-109).
      - `BroadphaseConfiguration{true}`: `resolvePairsSweep` (lines 722-776) gathers
        candidates (`gatherCandidates`, lines 689-714) and calls `resolvePair`
        (lines 670-683), which repeats the same sleep handling and calls
        `resolveContact`.
      - `resolveContact` returns early when both spheres are static (line 77), and
        when the pair does not overlap (`distanceSquared > radiusSum * radiusSum`,
        line 85). Otherwise it computes the normal, penetration, mass weights, relative
        normal speed, bounce and impulse in double and stores the corrected positions
        and velocities back to float.
   2. **Sphere-box pass** (lines 812-815). For each sphere index in insertion order,
      skipping sleepers, `resolveBox` (lines 120-160) runs against **every** static
      box in insertion order. It is never filtered, including with the broadphase on.
      `resolveBox` returns early for a static sphere (line 122) and when the closest
      box point is farther than the radius (`distanceSquared > radius * radius`,
      line 133). A center inside the box pushes out through the nearest face.
   3. **Floor pass** (lines 816-824), skipping sleepers and static spheres; floor
      enabled only.
3. **Sleep update** (sleep enabled, lines 826-845), then **commit** of `staged_` to the
   stored bodies and `++stepCount_` (lines 846-850).

Command and structural wake checks (`sphereTouchesSleeper`, lines 51-60;
`boxTouchesSleeper`, lines 62-73) use a 1% radius margin. They are a wake heuristic,
not a contact test, and they are outside `step()`.

Queries that already call `include/physics` helpers: `querySphere` and
`querySpherePairs` use `Sphere::intersects` (lines 340-344, 389-392); `queryAabb` and
`queryBoxesSphere` use `intersects_aabb_sphere` (lines 362-366, 407-410);
`queryBoxesAabb` uses `AABB::intersects` (lines 424-427). The segment queries are world
code. `step()` calls no `include/physics` helper.

### Shared primitives

| Helper | Provides | Precision | Ordering | Allocation | Supplies normal, depth, relative speed? |
|---|---|---|---|---|---|
| `Sphere::intersects` (`include/physics/Sphere.h:10-30`) | Overlap answer (bool, touching counts) | Double path when all six center values and both radii are finite and both radii are >= 0 (lines 14-22); otherwise float path (lines 23-29) | Not applicable (one pair) | None | No |
| `intersects_aabb_sphere` (`Sphere.h:35-60`) | Overlap answer (bool, touching counts) | Double path when all values are finite, `min <= max` per axis and radius >= 0 (lines 42-52); otherwise float path (lines 53-59) | Not applicable | None | No |
| `AABB::intersects` (`include/physics/AABB.h:12-18`) | Overlap answer for two boxes (inclusive) | Float only | Not applicable | None | No |
| `computeMTV` (`AABB.h:32-47`) | Box-box minimum translation (axis and depth) | Float only | Lowest axis index wins ties | None | No: box-box only, zero when touching or separated, no sphere case |
| `Broadphase` (`include/physics/Broadphase.h`) | Candidate pairs (`int` IDs) | Float bounds as given, no outward widening | `std::sort` by min x with no tie-break (lines 22-24); `std::sort` is not stable, so equal-min-x order is unspecified | `addObject` `push_back` (line 15); `computePairs` copies the object vector (line 21) and builds a new result vector (line 25) on every call | No; pairs are frozen at call time; no update, remove or clear API |
| `Narrowphase` (`include/physics/Narrowphase.h`) | Overlap answer through a `ShapeType` table of `std::function` | Whatever the registered function does | Not applicable | `test()` copies the `std::function` (line 22), which may allocate; `Shape` wraps a `std::variant` | No; `ContactResult` is `bool` (line 12); no functions registered by default; unregistered pairs print to `std::cerr` (line 27) and return false |

Planning findings checked against the code:

- `Sphere::intersects`: confirmed as stated (lines 14-22 double path, 23-29 float
  fallback). World bodies always take the double path: positions and velocities are
  validated finite on add and command, `advance` rejects non-finite results
  (line 659), `storeFloat` rejects non-finite or out-of-range corrections (lines 28-34),
  and radii are validated finite and > 0 (lines 20-26).
- `intersects_aabb_sphere`: confirmed (lines 42-52). The helper accepts `min <= max`;
  `addStaticBox` enforces `min < max` (line 271), so world boxes always take the
  double path.
- `AABB::intersects`: confirmed (inclusive float comparison). Converting the world's
  double sweep bounds to float needs outward rounding to stay conservative.
- `computeMTV`: confirmed float box-box only. Addition: it also returns a zero vector
  for exactly touching or separated boxes (`minOverlap > 0`, line 43).
- `Broadphase`: confirmed. Addition: there is no way to update, remove or clear
  objects, so per-step use needs a new instance (and its allocations) every pass.
- `Narrowphase`: confirmed. `tests/test_narrowphase.cpp` registers functions; the
  library registers none.
- World contact paths and existing coverage: confirmed as stated in the planning notes.

### Do the helpers' double paths match the world's no-contact tests?

From reading the code, for valid world bodies (finite, radius > 0, boxes with
`min < max`), yes:

- **Sphere-sphere.** `resolveContact` (line 81) and `spheresOverlap` (line 44) compute
  `double(second[a]) - first[a]` per axis; `Sphere{first}.intersects(Sphere{second})`
  computes `double(first[a]) - second[a]`. The difference of two floats promoted to
  double is the same magnitude with the opposite sign, and squaring removes the sign,
  so each squared term is bitwise identical. Both accumulate `0.0 + x0 + x1 + x2` in
  axis order, both form the radius sum as `double(r_first) + r_second` (addition is
  commutative in IEEE 754, so either call order gives the same sum), and both return
  "overlap" for `distanceSquared <= radiusSum * radiusSum` (the world's early return is
  the complement, `>`).
- **Sphere-box.** `resolveBox` (lines 126-130) computes
  `center - max(min, min(center, max))` per axis; the helper computes `min - v` below
  the box, `v - max` above it and `0.0` inside. The magnitudes are identical in each of
  the three cases (inside gives `center - center == 0.0`), so the squared terms,
  their axis-order sum and the comparison with `double(radius) * radius` are identical.
- **Differences found:** only outside world-valid inputs: the helpers fall back to float
  for non-finite values or negative radii, and `intersects_aabb_sphere` accepts
  `min == max`. Both are unreachable from `step()`. The helpers return only the overlap
  answer, so normal, penetration, relative speed and response remain world code in
  any case. The match also assumes the compiler evaluates both sources as written. The
  build used (MSVC x64 Release) sets no `/fp:` option, so the default `/fp:precise`
  applies and `/fp:contract` is not given; the generated code was not inspected, and
  other compilers or flags are not covered. `test_simulation_collision_parity` checks
  the boundary for its fixtures on this build only.

### Tests that fix the boundary and the default results

- `test_simulation_collision_parity` (`tests/test_simulation_collision_parity.cpp`):
  sphere-sphere pairs exactly touching along each axis direction, in a plane diagonal
  and a 3D diagonal, with mixed radii and near 1e5 m, plus one float step closer
  (`std::nextafter`) and one step farther; sphere-box fixtures touching a face, an edge
  and a corner (also near 1e5 m), one step inside and outside, a center inside the box
  and a center exactly on a face. With zero gravity and a tiny approaching velocity
  whose displacement rounds away, one step must change the moving sphere's velocity if
  and only if the helper reports overlap for the same positions. Each sphere-sphere
  fixture runs with the static sphere inserted first and second, and every fixture in
  a brute-force and a broadphase world. The helpers report touching as overlap,
  one step closer as overlap and one step farther as no overlap; the world agrees on
  all 102 cases.
- `test_simulation_collision_golden` (`tests/test_simulation_collision_golden.cpp`):
  default configuration, 64-bit FNV-1a over every sphere's BodyId, position, velocity
  and sleep state after every step, on (a) the committed street segment with the floor
  disabled (16 spheres, 240 steps, 4 iterations), (b) a seeded seam scene (48 spheres,
  24 boxes, floor, restitution and bounce threshold, 300 steps), (c) the same scene with
  the boxes added in reverse order (its hash must differ from (b)), and (d) sleeping
  enabled with host commands between steps (400 steps). The constants were captured
  from the d0fb9f1 world code with MSVC cl 19.51.36260 x64 Release and are never updated
  to match changed code.

A temporary mutation (no-contact tests changed from `>` to `>=` in `resolveContact` and
`resolveBox`, restored from a backup copy afterwards) made the parity test fail on the
first touching fixture and changed the golden hashes of scenes (b) and (d).

## Shared collision helpers in step()

Roadmap items 158 and 159 (collision closure, story P17C-002). This section records which
`include/physics` helpers `SimulationWorld::step()` now uses, how the opt-in broadphase
filters sphere-box contacts, and why the `Broadphase` and `Narrowphase` classes are still
not used. `include/physics` was not modified.

### Overlap decisions use the shared predicates

- `resolveContact` decides "no contact" with `Sphere::intersects`
  (through `spheresOverlap`, which is now a one-line call to the helper). The in-step
  sleep wake check in the pair pass also calls `spheresOverlap`, in the brute-force loop
  and in `resolvePair`.
- `resolveBox` decides "no contact" with `intersects_aabb_sphere`.
- Contact normal, penetration depth, relative normal speed, bounce, impulse and position
  correction remain world code, because the helpers return only a boolean. The world
  recomputes the per-axis offsets and squared distance after the helper says "overlap".
- Command and structural wake checks (`sphereTouchesSleeper`, `boxTouchesSleeper`) keep
  their 1% radius margin; they are a wake heuristic, not a contact test.
- Why this is safe: the double paths match the former inline tests for world-valid
  inputs (see "Do the helpers' double paths match the world's no-contact tests?"). The
  default results are unchanged on this build: every existing test,
  `test_simulation_collision_parity` (102 boundary cases) and
  `test_simulation_collision_golden` (all four constants) pass unchanged. No difference
  between a helper and the former arithmetic was found, so no part of the adoption was
  left open.
- Cost: the helpers re-check finiteness and recompute the squared distance that the
  world then computes again. This is a small extra per pair and per sphere-box test; it
  is reported, not judged, by `simulation_world_benchmark`.

### Sphere-box candidate filtering (opt-in)

With `BroadphaseConfiguration{true}` (no new setting) the sphere-box pass no longer tests
every box. Brute force stays the default and its loop is unchanged.

- **Index.** `boxSweep_` (private) holds one entry per static box: the box's float bounds
  (exact copies) and its position in insertion-ordered `boxes_`, sorted by minimum X with
  ties by index. `addStaticBox` inserts the new entry at its sorted position;
  `removeStaticBox` erases the entry and decrements the indices of later boxes, which
  keeps the sort order. Both then recompute the largest X extent of any box, padded like
  `boundsPad`. The index exists only when the broadphase is enabled; its storage is
  reserved for the world capacity at construction, and `std::vector::insert` within the
  reserved capacity does not reallocate.
- **Gather.** For a sphere at its current staged position, the query bounds are
  `center +- (radius + boundsPad(center, radius))` per axis computed in double, then
  rounded outward to float (`roundDownToFloat`/`roundUpToFloat`: `static_cast<float>`
  followed by one `std::nextafter` step outward when the cast rounded inward; beyond the
  float range the bound becomes the matching infinity). The sorted index is searched from
  the first entry whose minimum X may still reach the query (query minimum X minus the
  padded largest box width, minus a further pad), up to the query maximum X. Each entry
  with index >= `from` is tested with the shared `AABB::intersects` (inclusive) and
  collected; the collected indices are sorted ascending. The candidate buffer
  `candidates_` is shared with the sphere-sphere pass and reserved for the capacity.
- **Resolve and re-gather.** `resolveBoxesSweep` resolves candidates in ascending box
  index with the unchanged `resolveBox`. When a resolution changes the sphere's position,
  the boxes with a later insertion index are gathered again from the new position
  (`from = box + 1`). A resolution that changes only the velocity does not change any
  later overlap decision, so it needs no re-gather.
- **Why the results equal brute force.** Brute force calls `resolveBox` for boxes
  0..n-1 in order on one sphere; only those calls change the sphere. Between two position
  changes the sphere is fixed, so a later box that the exact predicate reports as
  overlapping or touching lies inside the conservative query bounds of that position and
  is collected. A box that is not collected does not touch the sphere when brute force
  reaches it, so `resolveBox` would have been a no-op. Static spheres skip the pass
  (`resolveBox` returns immediately for them), and sleeping spheres skip it as before.
- **Why the widening is needed.** The exact predicate evaluates rounded double
  arithmetic, so it can report touching when the true distance is slightly larger than
  the radius. Example (fixture 6 of the differential test): radius 1, center x = 1,
  box maximum x = -2^-60. The offset 1 + 2^-60 rounds to 1.0 in double, so the predicate
  reports touching, while unwidened bounds (minimum x = 1 - 1 = 0) exclude the box.
- **Allocation in step().** The sphere-box pass writes only to `candidates_` (reserved
  for the capacity; at most one entry per box, and box count never exceeds the capacity)
  and reads `boxSweep_`; it calls `std::lower_bound`, `std::sort` (in-place, unlike
  `std::stable_sort` it needs no buffer), `std::nextafter` and `resolveBox`, none of
  which allocates. So it makes no `operator new` and, by the same reasoning, no `malloc`
  call; only the `operator new` count is measured
  (`test_simulation_box_broadphase_differential`, and `simulation_world_benchmark` in
  P17C-003). `addStaticBox` and `removeStaticBox` stay within the reserved storage too,
  but they run between steps and are not measured.
- **Floor.** The floor is a half-space checked with one comparison per sphere; it needs
  no broadphase and has none.

### Sphere-sphere candidate test uses AABB::intersects

The sphere-sphere sweep keeps its existing behaviour (pass-start bounds, displacement
widening, row re-gather). Its entries now store the double, outward-widened bounds
rounded outward to float, and the candidate overlap test is the shared
`AABB::intersects`. Outward rounding only enlarges the bounds, so the candidate set can
only grow and the exact predicate still decides each pair. Adopted because
`test_simulation_broadphase_differential`, `test_simulation_collision_parity` and
`test_simulation_collision_golden` all stay identical.

### Broadphase and Narrowphase classes are not used in step()

Each incompatibility below is in `include/physics` and was not worked around there.

- **`Broadphase::computePairs` allocates on every call.** It copies the object vector and
  builds a new result vector each time; `test_simulation_shared_collision_limits` counts
  9 `operator new` calls per steady-state call for 16 objects. `step()` makes no
  steady-state allocation with the broadphase on (`test_simulation_box_broadphase_differential`
  counts 0 `operator new` calls inside the broadphase world's `step()` after two warm-up
  steps in every scene).
- **A pair list computed once from pass-start bounds misses contacts created in the same
  pass.** In the earlier-row displacement scene of
  `test_simulation_broadphase_differential`, the pass-start list contains (0, 2) but not
  (1, 2); resolving only the listed pair leaves sphere 2 at x = 1.2, overlapping sphere 1,
  while brute force resolves (1, 2) and ends at x = 1.1
  (`test_simulation_shared_collision_limits`).
- **No removal or update, `int` IDs, unwidened float bounds, `std::sort` without a
  tie-break.** From the code (`Broadphase.h`); BodyIds are 64-bit and boxes can be removed
  between steps. Not separately tested.
- **`Narrowphase` returns only a boolean and has no default registrations.**
  `ContactResult` is `bool` (checked with `static_assert`); an unregistered sphere-sphere
  pair of overlapping spheres reports "not colliding" and prints a diagnostic to
  `std::cerr`; after the caller registers a function it reports the overlap
  (`test_simulation_shared_collision_limits`). It supplies no normal, depth or response,
  and dispatch copies a `std::function` and needs `Shape` variants per call. The world
  instead calls the two shape predicates it needs directly, which is the part of the
  narrowphase it can share.

### Evidence

- `test_simulation_box_broadphase_differential`
  (`tests/test_simulation_box_broadphase_differential.cpp`): brute-force and broadphase
  worlds with exact bitwise equality of every sphere (ID, position, velocity, radius, mass,
  static flag), sleep state, static box list (ID and bounds) and `stepCount` after every
  step: (1) the committed street `.glb` (2 collision boxes) with the floor disabled, 40
  spheres on the road, roof, edges and beyond, 4 iterations, 240 steps; (2) a seeded grid
  of 132 boxes (100 touching tiles with seams, 8 steps with stacked boxes, 2 walls meeting
  at a corner, loose boxes) and 128 spheres of mixed radii and masses, 8 iterations,
  restitution, floor, 240 steps; (3) sleeping with host commands between steps (impulses,
  teleports, removing 12 tiles under resting spheres, re-adding 6 tiles, removing and
  adding a sphere, removing and adding another box), 300 steps; (4) the grid near
  1e5 m with 96 spheres, 200 steps; (5) the re-gather fixture (box 0 pushes the sphere
  into box 1, which its first bounds did not reach), 200 steps; (6) the widening fixture
  above, 200 steps. It also counts `operator new` calls inside the broadphase `step()`.
- Mutation check (P17C-002): disabling the box re-gather made fixture (5) fail; removing
  the widening and outward rounding from the box gather made fixture (6) fail. The source
  was restored from a backup copy each time.
- `test_simulation_shared_collision_limits`
  (`tests/test_simulation_shared_collision_limits.cpp`): the `Broadphase` and
  `Narrowphase` limits above.

Limits: equality is shown on these scenes with this compiler (MSVC x64 Release) and this
machine only; it is not a proof for all inputs and not a cross-platform determinism claim.
The broadphase remains opt-in; making it the default is a maintainer decision. Replay v1
and v2 still reject broadphase-enabled configurations.

## Removal while iterating (item 160 contract)

Scope (maintainer decision, 2026-12-04): a caller may iterate a snapshot or query result
and remove dynamic bodies between simulation steps. Mutation from inside `step()` is
outside the current contract.

- Results are caller-owned copies. `copySpheres`, `querySphere`, `queryAabb`,
  `queryBoxesSphere`, `queryBoxesAabb` and `querySpherePairs` write into buffers the
  caller supplies. Removing a body cannot invalidate such a buffer; its entries simply
  become stale IDs. A later call with a stale ID fails (`removeSphere`, `getSphere`,
  `isSphereSleeping` and every sphere command return false) without changing the world.
- Removal between steps is supported for dynamic and static spheres (`removeSphere`)
  and for static boxes (`removeStaticBox`). `bodyCount` drops by one per successful
  removal; removing the same ID again returns false.
- Survivors keep their IDs, their state (removal does not move or change any survivor;
  with sleeping enabled it can only wake sleepers that touched the removed body, which
  changes sleep state, not position or velocity) and their relative insertion order.
- IDs are never reused: spheres and boxes draw from one per-world counter, and a body
  added after a removal gets an ID greater than every ID issued before.
- Because the step resolves bodies in insertion order, a world after removals steps like
  a world built with only the survivors in the same order (same configuration, same
  boxes in the same insertion order). This is tested bit for bit, without sleeping, in
  the default brute-force path and with `BroadphaseConfiguration{true}`, on this compiler
  and machine only. With sleeping enabled the equivalence is not claimed, because a
  removal can wake neighbours and a freshly added body starts awake.
- Mutation from inside `step()` is outside the contract and is not possible today: the
  world has no callbacks and no contact events, so no caller code runs during a step.
  Requirement for future work (not implemented): if contact events or callbacks are
  added, a removal requested from them must be deferred until after the step commits,
  so that the step sees a fixed body set and the result does not depend on when in the
  step the request was made.

Evidence: `test_simulation_removal_during_iteration` iterates a `copySpheres` snapshot,
a `queryAabb` result and a `querySpherePairs` result. Inside each loop it removes every
second dynamic entry (pairs: the second member of every second pair, with repeated
members rejected inside the loop). Each fixture runs with brute force and with the
broadphase, with and without sleeping (12 runs). The scene has static boxes in contact
with spheres, and removal happens after 90 steps while spheres are touching and moving;
in the sleeping runs, sleeping spheres are present and at least one is removed. The test
checks stale-ID rejection for every sphere command, `bodyCount`, survivor IDs, state
and order, the next step and 60 further steps, no ID reuse, and (without sleeping) bit
equality with a reference world that never held the removed bodies after each of the
61 steps. A temporary swap-remove mutation of `removeSphere` makes it fail. Gravity,
contacts and sleeping are covered by `test_simulation_world`,
`test_simulation_contacts` and `test_simulation_sleeping` and are not re-tested there.

## Dynamic boxes (M4a, experimental)

Milestone M4a, batch 1 (decision recorded in `scripts/ralph/prd.json` design decisions,
2026-12-04): the first rotating body is a free dynamic cube in a zero-gravity world.

- State: `DynamicBoxBody` holds position (m), orientation (unit quaternion w, x, y, z,
  local to world), linear velocity (m/s), angular velocity (rad/s, world frame), half
  extents (m) and mass (kg). Crates share capacity and the ID counter with spheres and
  static boxes. `bodyCount()` keeps counting spheres and static boxes only;
  `dynamicBoxCount()` counts crates.
- Cube only: all three half extents must be exactly equal. For a solid cube of half extent
  h, I = m (2h)^2 / 6 about every axis through the center, so the world inverse inertia is
  the scalar 1/I in every orientation and the free-rotation equation has no gyroscopic
  term. Constant angular velocity between contacts is then exact; cuboids would need the
  inertia tensor rotated per step and the gyroscopic term, which this batch does not have.
- Zero gravity only: `addDynamicBox` refuses when any gravity component is nonzero,
  because crates have no floor or static-box contact yet (M4b lifts this).
- Validation: non-finite values, mass <= 0, half extent <= 0, non-cube extents, an
  orientation length further than 1e-4 from 1, nonzero gravity or full capacity refuse
  the add and leave the world unchanged. Accepted orientations are normalized.
- Integration (step phase 1b, after the sphere integration and before the contact
  iterations): position += velocity * dt in float; orientation q += 0.5 * dt * (0, w) * q
  in double, renormalized and stored as float. Over one full turn at 360 steps per turn
  the accumulated angle error is below 1e-3 rad and |q| stays within 1e-5 of 1 over
  10,000 steps (tested).
- Transactions: crate state is staged in storage reserved at construction and committed
  together with the spheres. A non-finite result fails the step with no change to any
  body, sleep state or `stepCount`.
- Defaults: with no crate the crate loops are empty, so every existing result is
  unchanged (golden, parity, differential and playground tests run unchanged).
- Unsupported in this batch: non-cube boxes; gravity; crate-floor, crate-static-box and
  crate-crate contact; friction, damping, resting, settling and sleeping of crates;
  commands on crates; crates in queries; replay and checkpoints of worlds with crates.
  Sphere-crate contact (RB-002) is described below.

### Sphere-crate contact (M4a RB-002)

- Ordering: in every contact iteration, after the sphere-sphere and sphere-box passes and
  before the floor pass, each staged sphere (insertion order) is resolved against each
  staged crate (insertion order). Brute force regardless of `BroadphaseConfiguration`
  (the test checks bitwise-identical traces with the broadphase on and off). The pass is
  skipped when there is no crate, so worlds without crates are unchanged.
- Detection, in the crate frame and in double: `p = R^T (x_s - x_c)` with R the rotation
  matrix of the stored quaternion; `c = clamp(p, -h, h)`; contact when
  `|p - c|^2 <= r^2` (touching included). Outside: `n_local = (p - c) / |p - c|`, depth
  `r - |p - c|`. Center inside or on the cube: the nearest face, ties in X, Y, Z order and
  minimum face before maximum face (strict `<`, as `resolveBox`); `c` is p moved onto
  that face, depth `face distance + r`. World normal `n = R n_local` (from the crate toward
  the sphere), arm `r = R c` (contact point relative to the crate center).
- Response (frictionless): `vn = (v_s - (v_c + w_c x r)) . n`; `e_eff = e` if
  `-vn >= bounceThreshold`, else 0; if `vn < 0`,
  `j = -(1 + e_eff) vn / (1/m_s + 1/m_c + |r x n|^2 / I)` with `I = m_c (2h)^2 / 6`,
  otherwise `j = 0`. Updates: `v_s += j n / m_s`, `v_c -= j n / m_c`,
  `w_c -= (r x n) j / I`. Static spheres use `1/m_s = 0`. Positional correction is linear
  only: `x_s += depth * (1/m_s) / (1/m_s + 1/m_c) * n`, `x_c -= depth * (1/m_c) / (...) * n`.
  All arithmetic in double, each result stored to float (`storeFloat`; a non-finite or
  out-of-range result fails the step).
- Sleep: a sleeping sphere that the detection reports as touching a crate is woken and
  resolved in the same iteration (no 1% wake margin; the margin is only for command and
  structural wake checks). A sleeper in lasting contact with a crate is woken every step.
- Invariants: for an outside contact `x_s - (x_c + r)` is parallel to n, so the impulse
  pair conserves linear momentum and angular momentum about any fixed point O, also with
  the corrected positions. Kinetic energy does not increase for `e <= 1`. The linear
  positional correction keeps the center of mass, but changes the orbital angular
  momentum about O by `mu * delta * n x (v_s - v_c)` (mu the reduced mass, delta the depth
  resolved); this is zero when the relative velocity is along n (centered face hits).
- Tolerances used by `test_simulation_sphere_crate_contact` (epsilon = FLT_EPSILON,
  S = steps since the last step before contact, iters = 4 contact iterations):
  - linear momentum: `2 * epsilon * (S * iters + 1) * M`, M = max of
    `m_s |v_s| + m_c |v_c|` over the interval (float rounding of each stored velocity,
    k = 2 covering both bodies and the vector norm);
  - angular momentum about O: `2 * epsilon * (S * (iters + 1) + 1) * Lambda + C_corr`,
    Lambda = max of `sum_b (|x_b| + |x_b - O|) m_b |v_b| + I |w_c|` (position rounding
    relative to |x_b| times momentum, velocity rounding times the lever |x_b - O|), and
    `C_corr = sum_i mu (u_{i-1} + |w_{i-1}| h sqrt(3)) dt |n_i x (v_s - v_c)_i|`, with
    `u = |v_s - v_c|`. The first factor bounds the depth resolved in step i (the relative
    approach in one step, including the crate corner speed); the second is the
    tangential relative speed at the end of the step, with n_i the test's own reference
    normal. This is the bound on the correction effect described above, not a free
    constant;
  - kinetic energy (may not increase): `4 * epsilon * (S * iters + 1) * K_before`.
  Measured on this machine (MSVC x64 Release): |dP| <= 1.2e-7 (tolerance >= 4.8e-6);
  |dL| <= 3e-7 for face hits along the normal (tolerance about 3e-5, C_corr = 0) and
  0.048-0.057 for edge hits and the 30-degree crate (tolerance 0.185-0.43, dominated by
  C_corr); dK <= 4.8e-7 for e = 1 (tolerance 1.9e-5). The off-center face hits match the
  closed-form single-contact spin within 3e-8 relative; +d and -d mirror exactly.
- Limits: frictionless, so a sphere grazing a face (relative velocity along the face)
  does not spin the crate; no rotational positional correction; one contact point per
  sphere-crate pair; crates ignore the floor, static boxes and other crates; tunneling is
  possible above the stability guidance (`|v| dt + |w| dt h sqrt(3)` at or below the
  smallest radius or half extent involved).

Evidence: `test_simulation_dynamic_box`, `test_simulation_sphere_crate_contact`
(detection boundary at touching and one float step either side for a face, edge and
corner of an axis-aligned and three rotated crates; center-inside tie rule; conservation
for centered, +d, -d, edge and rotated-crate hits at e = 0, 0.5, 1; closed-form spin;
separating and bounce-threshold behaviour; sleeping-sphere wake; static sphere as infinite
mass). Mutation check (RB-002): removing the angular term from the impulse denominator
makes the test fail (closed-form spin, relative error 0.125).

## Deferred domains

Particles, fluids and mixed-domain coupling (electrodynamics, quantum, thermodynamics,
fluid dynamics, nuclear, optics, solid state and classical-mechanics sibling libraries)
are **not implemented** in the world. No sibling library is linked into or coupled with
`phase17_simulation_world`. The requirements a future adapter must meet (host-owned
handles and ID mapping, explicit units, fixed-tick scheduling, staged commit and
rollback across all participating states) are recorded in the
"Future domain integration boundary" section of [README.md](README.md#future-domain-integration-boundary)
and are not duplicated here.
