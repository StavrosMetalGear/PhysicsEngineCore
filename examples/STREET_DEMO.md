# Street demo (Phase 23 Milestone M1) — handoff

`street_demo` is an experimental Windows OpenGL 1.1 window that loads the Blender-authored street
segment `assets/street/street_segment.glb`, adds its `COL_` boxes to a floor-disabled
`SimulationWorld`, and draws the scene and two spheres. It is a prototype, not a product; it makes
no cross-platform or determinism claim.

## Build prerequisite

Build the MSVC x64 Release configuration in `out/phase11-c-api` (the section 5 build in
`scripts/ralph/CLAUDE.md`):

```powershell
$vc = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
cmd /c "`"$vc`" >nul && cmake -S . -B out/phase11-c-api -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl.exe -DPHYSICSCORE_REPOS_DIR=D:/repos -DPHYSICSCORE_ENABLE_C_API_CHECKS=ON && cmake --build out/phase11-c-api"
```

## Launch

Paste into Git Bash from the repository root:

```bash
./out/phase11-c-api/street_demo.exe
```

The default asset path is compiled in as an absolute source path, so the executable works from
any working directory. Optional arguments:

- first argument: another `.glb` path to load instead of the committed asset;
- `--exit-after-frames N`: render N frames and exit with code 0 (launch smoke only; it does not
  check what is drawn).

If the asset cannot be loaded, a message box shows the loader error and the program exits with
code 1.

## Controls

| Key | Action |
| --- | --- |
| W / S | move forward / back along the view direction |
| A / D | strafe left / right |
| Page Up / Page Down | move up / down |
| Arrow keys | yaw (left/right) and pitch (up/down, clamped to ±85°) |
| F | drop the orange sphere B from (0, 6, 6); removes and re-adds it if present |
| R | reset: removes sphere B, respawns sphere A with a fresh body ID and a 1.0 s hold |
| Escape | quit |

Movement is 6 m/s and turning 1.5 rad/s, scaled by elapsed time, so speed does not depend on
frame rate. Keys act only while the window has focus.

## What should be visible on launch

- A grey road slab (20 m × 1 m × 6 m) with a tan building (6 m × 8 m × 6 m) behind it to the
  left; thin dark outlines mark the `COL_Road` and `COL_Building` collision boxes. There is no
  ground plane or grid: the world has no floor.
- A blue sphere (sphere A) above the road center at y = 6. It is held still for about one second,
  then falls and rests on the road surface.
- The window title then reads about `A y=1.50 on COL_Road | B not dropped | ...`.
- Pressing F drops an orange sphere at (0, 6, 6), in front of the road's near edge (+Z). It falls
  past the edge and out of view; the title shows its y, then `fell out of the world` once it is
  below y = -50 and removed.

## Simulation details and limits

- Fixed step 1/60 s with a wall-clock accumulator (elapsed time capped at 0.1 s per frame, at most
  8 steps per frame, excess backlog dropped); drawn positions are interpolated between the
  previous and current step.
- Sphere radius 0.5 m, gravity −9.81 m/s², 4 contact iterations, no restitution; the floor is
  disabled with `FloorConfiguration{false}`.
- Visual boxes are drawn from their bounds only (the loader does not read vertices). Camera math
  is in `examples/street_demo_camera.h` and is tested by CTest `test_street_demo_camera`; the
  window itself is not run by CTest.
- Manual visual verification: PENDING until a person has launched the window and recorded what
  they saw.

## Collision playground (Milestone M1b)

`street_demo --playground` opens the same window on a collision playground: a triangle of ten
colored spheres rests (asleep) on the road, you aim with the camera and press Space to launch a
sphere along the view direction, the group wakes and scatters across the road, onto the ground and
against the building, and R resets the shot. It is host code (`examples/street_playground.{h,cpp}`)
over the unchanged experimental `SimulationWorld`; plain `street_demo.exe` keeps the M1 behaviour
described above. It is a prototype, not a product.

### Launch

Paste into Git Bash from the repository root (after the build prerequisite above):

```bash
./out/phase11-c-api/street_demo.exe --playground
```

Optional arguments, combinable with `--playground`: a first-argument `.glb` path, `--exit-after-frames N`
(launch smoke only), and `--auto-launch-frame N` (performs the Space action once when frame N is
rendered; for automated smoke runs, it does not check what is drawn).

### Controls

| Key | Action |
| --- | --- |
| Space | launch a sphere from 1 m ahead of the camera along the view direction (first press only; holding the key does not repeat) |
| R | reset: rebuild the scene (group asleep again, projectiles removed, shot count 0) and restore the starting camera; the launch speed is kept |
| Z / X | launch speed −2 / +2 m/s, clamped to 6–20 m/s |
| W / S, A / D | move forward / back, strafe left / right |
| Page Up / Page Down | move up / down |
| Arrow keys | yaw and pitch (pitch clamped to ±85°) |
| Escape | quit |

F is not used in playground mode. Keys act only while the window has focus. The window title shows
the spheres in the world, projectiles in use / 12, awake spheres, launch speed, shots since reset,
the result of the last Space press (`launched`, `blocked (start point occupied)` or
`refused (camera too high)`) and the key list. The crosshair at the screen center marks the launch
direction; the projectile then follows gravity.

### Scene numbers

All numbers are `constexpr` in `examples/street_playground.h`.

- Group: 10 spheres in a single-layer triangle of 4 rows (1, 2, 3, 4) on `COL_Road`, apex at
  (−3, 1.5, 1.5) toward the camera, rows extending toward −Z (the building side), spacing 1.02 m
  (0.02 m gap, so no pair starts in contact). Each group sphere has its own color.
- Spheres: radius 0.5 m; group and projectile mass 1 kg; projectiles are magenta.
- Launch speed: default 14 m/s, minimum 6, maximum 20, step 2. Launches whose start point is above
  Y = 10 m are refused (host rule, see stability below).
- Starting camera: eye (−3, 3, 8) looking at (−3, 2, 1.5), straight along −Z and slightly down.
- World: fixed step 1/60 s (same accumulator, 8-step cap and interpolation as M1), gravity
  −9.81 m/s², 4 contact iterations, restitution 0.8 for contacts closing faster than the 1.0 m/s
  bounce threshold, floor enabled at Y = 0 (drawn as a green ground plane with a 2 m grid),
  sleeping enabled (below 0.05 m/s for 30 steps = 0.5 s), brute-force contacts.
- Bounds: at most 12 projectiles at once (the oldest is removed when a 13th is launched); any
  sphere farther than 60 m horizontally from the origin is removed after the step. World
  capacity 24 (2 boxes + 10 + 12).
- Reset builds a new world and pre-steps it headlessly (at most 600 steps) until every group
  sphere sleeps, so the first frame already shows a resting group.

Stability reasoning: all spheres have radius 0.5 m, so the documented guidance
(`experimental/PHASE17_DESIGN.md`, "Units, conventions and stability limits") asks every sphere to
move at most 0.5 m per 1/60 s step, i.e. below 30 m/s. A projectile starts at most 20 m/s and at
most 10 m high, so gravity can add at most sqrt(20² + 2 · 9.81 · 9.5) ≈ 24.2 m/s; equal-mass
contacts with restitution ≤ 1 add no energy. CTest `test_street_playground` checks |v| · dt ≤ 0.5 m
on every step of its scenarios (largest measured 0.344 m at 20 m/s); the world does not enforce it.

### Limits

- No friction, rolling resistance or damping in the engine: scattered spheres keep their
  horizontal speed until a contact removes it, slide across road and ground without coming to rest
  by themselves, and are removed once they pass 60 m.
- No rotation: spheres slide and never roll or spin (rotation is planned for Milestone M4).
- No contact events or callbacks: the awake count and other feedback come from queries,
  velocities and the sleeping flag between steps.
- No continuous collision detection: the launch speed is capped (and high launches refused)
  instead, so a fast sphere cannot pass through a thin object in one step.
- Restitution and the bounce threshold are world-wide, not per body or per surface. Because of
  this the projectile can rebound toward the camera and briefly occupy the launch point; Space then
  shows `blocked (start point occupied)` and adds nothing.
- Repeatability (the same shot after R gives the same result) is checked for the same build and
  machine only; no cross-compiler or cross-platform claim.
- CTest runs the playground headlessly (`test_street_playground`); the window itself is not run by
  CTest, and launch smoke runs only check the exit code.

### Your first shot (manual check)

Launch with the command above and, without moving the camera, confirm:

1. The group of ten spheres sits on the grey road straight ahead, as a triangle pointing at you
   with its red apex sphere nearest; every sphere is a different color, all look dim (asleep), and
   none moves; the title reads `awake 0` and `shots 0`. The ground plane is green under the road and the tan building is behind the group.
2. Press Space once: a magenta sphere flies forward from just in front of the camera under the
   crosshair and hits the red apex sphere about a third of a second later.
3. The red sphere brightens and moves away from you, the rest of the group brightens and scatters,
   and the title's awake count rises from 0 to 11 (all ten group spheres plus the projectile).
4. Within about two to three seconds spheres slide off the far edge of the road, drop onto the
   ground and at least one (a back-row sphere) hits the building wall; spheres keep sliding and
   eventually leave view.
5. Press R: the same resting, dimmed triangle and starting view return and the title shows
   `shots 0`; pressing Space again gives the same shot and the same scatter.

To record the observation, write what you saw (each point confirmed or what differed, plus the date)
under the Phase 23 MILESTONE M1b STATUS in `ROADMAP.txt` or in this section. Until a person has
done that, the M1b manual visual check stays PENDING.
