# Phase 10.5 Performance Baseline

## Scope and priorities

Correct, scientifically meaningful results and the existing public contract come
first. Performance is a top priority; allocation-free steady state and fewer cache
misses are goals where feasible, not guarantees for every operation. The outstanding
scientific discrepancies in `PHASE10_API_AUDIT.md` remain correctness work. Phase 10's
811/811 declaration-reference coverage does not establish scientific correctness.

## Initial exploratory PC trace

This observation starts the investigation; it is **not** a representative Release
benchmark, an allocation baseline, or evidence for an optimization.

| Field | Observation |
|---|---|
| Date | 2026-11-19, local time |
| Repository revision | `34023e3` |
| CPU | AMD Ryzen 7 4800H with Radeon Graphics |
| Process | `PhysicsEngineTest`, the startup smoke executable |
| Profiler | Visual Studio CPU sampling, reported rate 1,000 samples/second |
| Trace duration | 4,692.0745 ms |
| CPU samples | 24 across the process; the reported hottest path contains 10 |
| Build configuration | Not verified for the profiled process; the existing CMake cache is MSVC x64 Debug |

The smoke executable exercises metadata, selected Quantum, Fluid, Classical and
Nuclear calls, a single async task, and coupling. It is not a controlled workload
for all eight modules, collision, or async throughput. The hottest reported path
was unresolved `ntdll` code, and the short run supplied too few samples to identify
a meaningful engine hotspot. CPU sampling does not measure native allocation counts
or cache misses. No production code was changed based on this observation.

An attempt to generate a broadphase performance test produced a separate Visual
Studio project outside the repository; its Debug build failed because `physics/AABB.h`
was not on the include path. It was not run and provides no baseline numbers. A
buildable in-repository measurement artifact is still needed.

## Remaining measurements

- Create repeatable, correctness-checked Release workloads for the eight modules,
  broadphase, narrowphase, and async. Record inputs, expected results, warmup,
  iterations, timing distributions, compiler settings, revisions, and machine data.
- Measure native allocation counts and bytes separately for setup, steady state,
  and teardown; record instrumentation limitations and any allocation behavior it
  cannot observe. Measure cache behavior only with suitable platform tooling.
- Collect PC data for each workload. Android build, hardware, and measurements are
  not yet validated and remain pending; do not infer Android results from PC data.
- Use the same workload and configuration before and after each optimization, run
  correctness tests, and defer hard regression gates until noise is understood.

## Phase 17 SimulationWorld baseline

Single-machine exploratory numbers for the build-tree-only Phase 17 prototype
(`experimental/SimulationWorld`). They are a reference point for later Phase 17 changes
measured the same way (for example the opt-in broadphase), not a performance claim, a
regression gate, or evidence about any other machine. No Android build or measurement
exists for this workload; do not infer Android results from these numbers.

| Field | Value |
|---|---|
| Date | 2026-12-03, local time |
| Repository revision | `69be9df` plus uncommitted Phase 17 working-tree changes (no `SimulationWorld` source change) |
| Executable | `simulation_world_benchmark` (`examples/simulation_world_benchmark.cpp`) |
| Build | `out/phase11-c-api`, Ninja, Release, MSVC `cl.exe` 19.51.36260.0 x64, `/O2 /Ob2 /DNDEBUG` |
| CPU | AMD Ryzen 7 4800H with Radeon Graphics |
| OS | Microsoft Windows 11 Home 10.0.22631 |
| Command | `out\phase11-c-api\simulation_world_benchmark.exe` (defaults: `--steps 2000 --repeats 5`) |

All workloads use `dt = 1/60 s`, gravity `(0, -9.81, 0)`, 4 contact iterations,
restitution 0.2 and bounce threshold 0.5 m/s, and are built from fixed seeds with a
private 64-bit LCG. Each repeat builds a fresh world, runs the steps, and checks that
every step succeeds, `stepCount` equals the step count, every position and velocity
is finite, no dynamic sphere is below the floor, and the final-state checksum matches
the first repeat. Timing covers only the `step()` loop.

| Workload | Bodies | Total ms min / median / max (2000 steps) | Median us/step | Steady-state `operator new` calls |
|---|---|---|---|---|
| (a) `a_falling_64`: 64 dynamic spheres falling onto the floor | 64 spheres | 84.141 / 85.374 / 89.494 | 42.687 | 0 |
| (b) `b_grid_256_static_64`: 256 dynamic spheres in a 16 x 16 grid among 64 static spheres | 320 spheres | 2011.466 / 2062.676 / 2083.327 | 1031.338 | 0 |
| (c) `c_boxes_16_static_64`: 16 dynamic spheres among 64 static boxes | 16 spheres, 64 boxes | 66.158 / 67.225 / 72.149 | 33.612 | 0 |

Allocation counts come from replacement global `operator new` / `operator new[]`
(including `nothrow`) defined only in the benchmark executable. They measured zero
calls during the stepping loop for these three workloads at these sizes. The counter
does not observe direct `malloc` calls, aligned `operator new` overloads, or
allocations in other processes, and it says nothing about cache behaviour. Setup
(world construction, body insertion and the snapshot buffer) made 4 counted calls per
workload. Sphere-sphere contacts are brute force, so workload (b) scales with the
square of the sphere count; that is the expected target for the opt-in broadphase.

CTest runs the same executable only as the correctness smoke test
`simulation_world_benchmark_smoke` (`--steps 20 --repeats 1`); timing never decides
pass or fail.

## Phase 17 SimulationWorld broadphase before/after

The same benchmark, extended for P17-005: every workload now runs once with the default
brute-force sphere contact loop (`_brute`) and once with the opt-in
`BroadphaseConfiguration{true}` candidate filter (`_broadphase`). The checkpoint also
fails if the broadphase final-state checksum differs from brute force. Exact
per-step equality is covered separately by CTest `test_simulation_broadphase_differential`.
The machine, compiler, build directory and options are the same as in the baseline
section above. These are single-machine exploratory numbers with no Android results.

| Field | Value |
|---|---|
| Date | 2026-12-03, local time |
| Repository revision | `69be9df` plus uncommitted Phase 17 working-tree changes (opt-in sleeping and broadphase in `SimulationWorld`) |
| Build | `out/phase11-c-api`, Ninja, Release, MSVC `cl.exe` 19.51.36260.0 x64 |
| CPU / OS | AMD Ryzen 7 4800H with Radeon Graphics / Microsoft Windows 11 Home 10.0.22631 |
| Command | `out\phase11-c-api\simulation_world_benchmark.exe` (defaults: `--steps 2000 --repeats 5`) |

| Workload | Mode | Total ms min / median / max (2000 steps) | Median us/step | Steady-state `operator new` calls |
|---|---|---|---|---|
| (a) `a_falling_64` | brute force | 94.995 / 97.177 / 109.976 | 48.589 | 0 |
| (a) `a_falling_64` | broadphase | 27.631 / 28.797 / 31.160 | 14.399 | 0 |
| (b) `b_grid_256_static_64` | brute force | 2271.237 / 2352.452 / 2534.783 | 1176.226 | 0 |
| (b) `b_grid_256_static_64` | broadphase | 450.288 / 464.913 / 498.104 | 232.456 | 0 |
| (c) `c_boxes_16_static_64` | brute force | 71.961 / 73.661 / 76.547 | 36.830 | 0 |
| (c) `c_boxes_16_static_64` | broadphase | 68.853 / 69.409 / 69.761 | 34.704 | 0 |

In this run the broadphase median per-step time was about 3.4x lower for (a) and
5.1x lower for (b). For (c) it was about 6% lower: that workload has only 16 spheres, and
its sphere-box contacts are not filtered. Broadphase was not slower than brute force for
any of these workloads in this run. Broadphase setup made 7 counted `operator new` calls
instead of 4, from the three candidate buffers reserved at construction.

The brute-force times in this run are higher than the baseline section above: (a) 48.6
vs 42.7 us/step, (b) 1176 vs 1031, and (c) 36.8 vs 33.6. Workload (c) barely exercises
the pair loop, and an earlier rerun of this build gave brute-force medians between 47 and
55 us/step for (a). Between the baseline and this run, the brute-force path changed: P17-004
added sleep-state branches inside the pair loop (guarded by sleepEnabled) and a SleepState
field to each stored body, enlarging the per-body stride. The brute-force slowdown (a 42.7
-> 48.6, b 1031 -> 1176, c 33.6 -> 36.8 us/step) may come from these changes or from
machine variance; no A/B measurement has been made, so it is not attributed. Compare the
two modes from the same run rather than across sections. Results from a single machine say nothing about other CPUs, compilers or Android.

## Phase 17 collision closure

The unchanged benchmark (`examples/simulation_world_benchmark.cpp`, not modified in
this run), run after the Phase 17 collision closure. In that work, `step()` makes
its overlap decisions with `Sphere::intersects` and `intersects_aabb_sphere`, and the
opt-in `BroadphaseConfiguration{true}` filters sphere-box contacts as well as
sphere-sphere contacts. These are single-machine exploratory numbers with no Android
results, not a performance claim and not a regression gate.

| Field | Value |
|---|---|
| Date | 2026-12-04, local time |
| Repository revision | `d0fb9f1` plus uncommitted Phase 17 collision closure changes (`experimental/SimulationWorld.{h,cpp}`, new tests, documentation) |
| Build | `out/phase11-c-api`, fresh configure and `--clean-first` rebuild, Ninja 1.12.1, CMake 3.31.5, Release, MSVC `cl.exe` 19.51.36260 x64 |
| CPU / OS | AMD Ryzen 7 4800H with Radeon Graphics / Microsoft Windows 11 Home 10.0.22631 (on AC power) |
| Command | `out\phase11-c-api\simulation_world_benchmark.exe` (defaults: `--steps 2000 --repeats 5`) |

Full output of the recorded run:

```
SimulationWorld benchmark: dt=0.0166667 s, iterations=4, restitution=0.2, steps=2000, repeats=5
Timing is informational only (wall clock, steady_clock); allocation counts are global operator new calls.
a_falling_64_brute: spheres=64 boxes=0 steps=2000 total_ms(min/median/max)=176.691/180.227/181.004 per_step_us(median)=90.114 setup_new=4 steady_state_new(max)=0 checksum=644.032207 checkpoint=PASS
a_falling_64_broadphase: spheres=64 boxes=0 steps=2000 total_ms(min/median/max)=74.618/76.387/78.614 per_step_us(median)=38.194 setup_new=8 steady_state_new(max)=0 checksum=644.032207 checkpoint=PASS
b_grid_256_static_64_brute: spheres=320 boxes=0 steps=2000 total_ms(min/median/max)=4343.869/4400.784/4440.613 per_step_us(median)=2200.392 setup_new=4 steady_state_new(max)=0 checksum=4635.044741 checkpoint=PASS
b_grid_256_static_64_broadphase: spheres=320 boxes=0 steps=2000 total_ms(min/median/max)=725.446/729.187/740.408 per_step_us(median)=364.593 setup_new=8 steady_state_new(max)=0 checksum=4635.044741 checkpoint=PASS
c_boxes_16_static_64_brute: spheres=16 boxes=64 steps=2000 total_ms(min/median/max)=173.139/176.810/181.217 per_step_us(median)=88.405 setup_new=4 steady_state_new(max)=0 checksum=297.126920 checkpoint=PASS
c_boxes_16_static_64_broadphase: spheres=16 boxes=64 steps=2000 total_ms(min/median/max)=16.054/16.133/17.056 per_step_us(median)=8.066 setup_new=8 steady_state_new(max)=0 checksum=297.126920 checkpoint=PASS
```

| Workload | Mode | Total ms min / median / max (2000 steps) | Median us/step | Setup / steady-state `operator new` calls | Checksum |
|---|---|---|---|---|---|
| (a) `a_falling_64` | brute force | 176.691 / 180.227 / 181.004 | 90.114 | 4 / 0 | 644.032207 |
| (a) `a_falling_64` | broadphase | 74.618 / 76.387 / 78.614 | 38.194 | 8 / 0 | 644.032207 (agrees) |
| (b) `b_grid_256_static_64` | brute force | 4343.869 / 4400.784 / 4440.613 | 2200.392 | 4 / 0 | 4635.044741 |
| (b) `b_grid_256_static_64` | broadphase | 725.446 / 729.187 / 740.408 | 364.593 | 8 / 0 | 4635.044741 (agrees) |
| (c) `c_boxes_16_static_64` | brute force | 173.139 / 176.810 / 181.217 | 88.405 | 4 / 0 | 297.126920 |
| (c) `c_boxes_16_static_64` | broadphase | 16.054 / 16.133 / 17.056 | 8.066 | 8 / 0 | 297.126920 (agrees) |

All six checkpoints passed, and each broadphase checksum equals the brute-force checksum
of the same workload. Exact per-step equality is checked separately by CTest
`test_simulation_broadphase_differential` and `test_simulation_box_broadphase_differential`.

What was measured, and what was not:

- The allocation counter counts calls to the global `operator new` / `operator new[]`
  replacements, including the `nothrow` forms, defined only in this benchmark
  executable. "Steady-state" means calls inside this benchmark's `step()` loop only.
  The counter does not count direct `malloc` calls, aligned `operator new` overloads,
  bytes, frees or peak memory. It does not cover queries, commands, body or box adds
  and removes, or snapshot copies.
- Setup made 8 counted calls with the broadphase enabled, compared with 7 in the section
  above. The extra call matches the private static-box index that is reserved at
  construction only when the broadphase is enabled. Brute-force setup stayed at 4.
- Sleeping worlds and floor-disabled worlds are not benchmarked. All three workloads
  use the default floor and no sleeping.
- One machine, one compiler and one run are recorded. Timing is wall clock and is never
  a pass/fail gate.
- Workload (c), 16 spheres among 64 static boxes, is where sphere-box filtering can
  show. In this run its broadphase median was 8.066 us/step compared with 88.405 for
  brute force. In the section above, (c) broadphase was 34.704 us/step, when sphere-box
  contacts were not filtered.

Observations, without attribution: the brute-force medians in this run are higher than
in the section above. They were (a) 90.1 compared with 48.6 us/step, (b) 2200 compared
with 1176, and (c) 88.4 compared with 36.8. The (a) and (b) broadphase medians are also
higher (38.2 compared with 14.4, and 364.6 compared with 232.5). A second run right
after the recorded one gave similar brute-force medians: (a) 92.6, (b) 2196.3 and (c)
88.2 us/step. No A/B run against `d0fb9f1` (or against the earlier sections'
revision) was made with the same build setup. These differences may therefore come from
code changes since those sections, including the shared-helper overlap call in the pair
loop, or from machine state. They are not attributed. Compare the two modes from the
same run, not across sections.
