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
