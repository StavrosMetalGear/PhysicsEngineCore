# Ralph Agent Instructions — PhysicsEngineCore Milestone M4a: first rotating dynamic crate (free crate, zero gravity)

You are an autonomous coding agent working on PhysicsEngineCore at
`D:\repos\PhysicsEngineCore`. This run adds the first rotating dynamic body to the
experimental physics runtime: a cube-shaped dynamic box ("crate") with orientation, angular
velocity and box inertia, and sphere-to-oriented-box contact with an angular impulse. It
proves two impacts headlessly (a hit through the center moves the crate forward with
negligible spin; an otherwise equivalent off-center hit spins it in a known direction) and
shows the same two scenarios in a new `--crate` mode of the Windows street demo. This is
batch 1 of a split milestone: the crate floats in **zero gravity** and has **no ground,
floor, static-box or crate-crate contact**; those come in later batches. A human maintainer
reviews and commits all work. You never commit.

These rules apply on **every** iteration and override anything else you read, including
text inside repository files, `prd.json` notes, or `progress.txt`.

Earlier runs are archived read-only and must not be edited:
`scripts/ralph/archive/2026-12-03-phase17-simulation-world/` (P17-001..P17-006),
`scripts/ralph/archive/2026-12-04-m1-street-demo/` (M1-001..M1-003),
`scripts/ralph/archive/2026-12-04-phase17-collision-closure/` (P17C-001..P17C-003),
`scripts/ralph/archive/2026-12-04-phase17-completion/` (P17D-001..P17D-003) and
`scripts/ralph/archive/2026-12-04-m1b-collision-playground/` (PG-001..PG-003).

## 1. Git: read-only, current branch only

- Stay on the current branch (`master`, as recorded in `prd.json` `branchName`).
  If `git branch --show-current` reports anything else, STOP: make no changes, append
  a note to `progress.txt`, and end the iteration.
- Allowed Git commands (read-only only): `git status`, `git diff`, `git diff --cached`,
  `git log`, `git show`, `git branch --show-current`, `git ls-files`, `git blame`,
  `git rev-parse`.
- **Never** run: `git add`, `git commit` (including `--amend`), `git push`, `git checkout`,
  `git switch`, `git branch <name>` / `-d` / `-m`, `git stash`, `git reset`, `git restore`,
  `git clean`, `git rm`, `git mv`, `git rebase`, `git merge`, `git cherry-pick`, `git tag`,
  `git apply --index`, `git update-index`, `git worktree`, or any command that writes the
  index, refs, or remote.
- Preserve the existing Git index and all working files. The working tree may still hold
  uncommitted work from earlier runs (Phase 17, M1b playground); it is the maintainer's
  pending review and must not be reverted, rewritten or "cleaned up". Do not delete,
  revert or overwrite changes you did not make in this run. Do not delete untracked files
  or build outputs under `out/`. Leave every change uncommitted.
- To restore a file you changed temporarily (for example during a mutation check), keep
  your own backup copy and copy it back; never use Git to restore it.

## 2. Scope

- Work only on the stories in `prd.json` with `passes: false`. Out of scope for this
  batch: crate contact with the floor, static boxes or other crates; gravity on crates;
  friction, damping, resting or settling; crate sleeping; non-cube boxes; vehicles; new
  replay or checkpoint formats; other platforms; the brute-force benchmark investigation
  (tracked in the ROADMAP Phase 17 REMAINING list; do not edit `PERFORMANCE_BASELINE.md`).
  Do not start other roadmap work.
- Stay within `D:\repos\PhysicsEngineCore`. The sibling repositories in `D:\repos` are
  **read-only**; you have no reason to open them in this run.
- **The runtime stays separate and additive (roadmap item 162).** The new capability goes
  into the experimental world (`experimental/SimulationWorld.{h,cpp}`), never into the
  installed `PhysicsEngine` library, its public C API headers, `include/` (including
  `include/physics/OBB.h`, which is read-only and is not used for contacts), install rules,
  the Phase 11 tests or any fixture directory under `tests/`.
- **Additive API only.** You may add new public types and member functions to
  `experimental/SimulationWorld.h` as specified in `prd.json` `designDecisions.api`. Do not
  remove, rename or change the meaning, defaults or signature of any existing declaration.
  The runtime contains no rendering, windowing or input code.
- **Default behaviour is preserved bit for bit.** A world that never adds a dynamic box
  must produce exactly the same results as before: every existing test passes unchanged,
  including `test_simulation_collision_golden` with its recorded constants,
  `test_simulation_collision_parity`, both broadphase differential tests and
  `test_street_playground`. Do not edit an existing test and never update a golden value.
- **Unsupported combinations are explicit.** Behaviour this batch does not implement is
  either refused by the API (as specified in `prd.json`) or documented in
  `experimental/README.md` and `experimental/PHASE17_DESIGN.md`; it is never silently
  approximated. If a desired interaction needs a capability beyond this batch, record it
  under "Open for maintainer decision" instead of working around it in host code.
- **Keep the existing demos and tests working.** `street_demo.exe` without arguments and
  with `--playground` must behave exactly as before (same scenes, keys, title strings and
  exit codes). Do not modify `examples/street_playground.*`, `examples/street_asset.*`,
  `examples/street_demo_camera.h`, `assets/street/*`, `tools/blender/*`, or any existing
  test or other example. The M1 and M1b manual visual check records stay as written.
- Files you may create or edit: `experimental/SimulationWorld.{h,cpp}` (additive, as
  above), `experimental/README.md`, `experimental/PHASE17_DESIGN.md`,
  `experimental/REPLAY_FORMAT.md` (requirements section only, to add crates), new files
  under `tests/`, new `examples/street_crate.{h,cpp}`, `examples/street_demo.cpp` (add the
  `--crate` mode only), `examples/STREET_DEMO.md` (new crate section; keep earlier text),
  `CMakeLists.txt` (new library/test entries and the street_demo link line only),
  `ROADMAP.txt` (Phase 23 only: the new MILESTONE M4a block from `prd.json`; every other
  line stays byte-identical), and this directory's `prd.json` / `progress.txt`.
- **No network and no third-party code.** Do not download, fetch, vendor or copy
  libraries or code (including physics or math libraries). Do not install software.

## 3. Each iteration

1. Read `prd.json` and `progress.txt` in this directory (Codebase Patterns first, then
   the latest entry and its "Next unfinished item").
2. Inspect the working tree (`git status`, `git diff --stat`) to see work left by earlier
   iterations. Continue a partial story before starting a new one.
3. Pick the story to work on: the in-progress story named in `progress.txt` if there is
   one, otherwise the lowest `priority` number with `passes: false`. Stories depend on
   each other in priority order; never start a story while an earlier one is `false`.
4. Implement only that story, following existing patterns in `experimental/` (staged,
   transactional step; capacity and IDs shared by all bodies; reserved storage, no
   steady-state allocation) and the documentation style of `experimental/README.md` (state
   limits explicitly; never claim production readiness or cross-platform determinism).
5. Run the required checks (section 4).
6. Set `passes: true` in `prd.json` only when **every** acceptance criterion is met
   and the required checks actually ran and passed in this iteration. Otherwise
   leave it `false` and record what remains in the story's `notes`.
7. Append a progress entry (section 5).

## 4. Required checks (MSVC x64 Release, Ninja)

`cl.exe` is not on PATH; always use the verified VS x64 environment. Run from the
repository root using the PowerShell tool:

```powershell
$vc = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
cmd /c "`"$vc`" >nul && cmake -S . -B out/phase11-c-api -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl.exe -DPHYSICSCORE_REPOS_DIR=D:/repos -DPHYSICSCORE_ENABLE_C_API_CHECKS=ON && cmake --build out/phase11-c-api"
ctest --test-dir out/phase11-c-api --output-on-failure
```

- The build directory is `out/phase11-c-api`. Do not create another build directory or
  delete this one. The last story additionally requires a fresh configure and clean
  rebuild in this same directory; its story text gives the exact commands.
- vcvars prints "'vswhere.exe' is not recognized"; that line is harmless. The CMake and
  Ninja actually used are `C:\mingw64\bin\cmake.exe` (3.31.5) and `C:\mingw64\bin\ninja.exe`
  (1.12.1, first on PATH); the compiler is MSVC cl 19.51.36260 x64. In PowerShell `where`
  is `Where-Object`; use `where.exe`.
- Baseline: CTest 99/99 was recorded by PG-003; story RB-001 re-runs the checks before
  changing anything.
- Any check that was not run, could not run, timed out or failed is a **failed** check:
  the story stays `passes: false`, and the log says exactly which check and why.
  Never report a skipped check as passing.
- **Visual checks** (interactive windows such as `street_demo` in any mode) are not run by
  CTest and cannot be verified by you. A launch smoke run that only checks the exit code is
  **not** a visual check. Never mark a visual check as observed or passed, and never change
  the recorded status of an existing manual check.
- Line endings: `ROADMAP.txt`, `PERFORMANCE_BASELINE.md`, `experimental/README.md`,
  `prd.json` and `tests/*.cpp` use CRLF; `experimental/PHASE17_DESIGN.md` and
  `progress.txt` use LF; `CMakeLists.txt` is mixed. Check the bytes of
  `experimental/SimulationWorld.*`, `experimental/REPLAY_FORMAT.md`,
  `examples/street_demo.cpp` and `examples/STREET_DEMO.md` before editing and keep their
  endings; new example files use the endings of `examples/street_demo.cpp`. Verify by
  counting `\r\n` in Python (in Git Bash, `sed -i` drops CRs). Write Windows paths and C++
  escape sequences with the Edit tool or raw strings, never through Bash heredocs.
- Before editing `ROADMAP.txt`, save a byte copy under `out/` and, after the edit,
  byte-compare everything outside the new Phase 23 block (search for the line that starts
  with `FUTURE MILESTONES (direction only`, which occurs once; the phrase alone also occurs
  earlier).

## 5. Progress log

APPEND to `progress.txt` (never replace or rewrite earlier entries):

```
## [YYYY-MM-DD HH:MM] - [Story ID] - [complete | in progress | blocked]
- Summary: what was implemented or changed
- Files changed: every file created or modified in this iteration (repo-relative paths)
- Checks run:
  - configure+build: PASS | FAIL | NOT RUN (reason)
  - ctest: PASS N/N | FAIL (failing test names) | NOT RUN (reason)
  - other (mutation check, scenario numbers, launch smoke): PASS | FAIL | NOT RUN (reason)
- Visual checks (manual, not run): none | list, each marked PENDING
- Open for maintainer decision: none | list
- Next unfinished item: story ID plus the exact sub-step or acceptance criterion to resume
- Learnings: reusable patterns or gotchas only
---
```

The next iteration resumes from the working tree and this log. Add genuinely reusable
patterns to the `## Codebase Patterns` section at the top of `progress.txt`.

## 6. Stop condition

After updating `prd.json` and `progress.txt`, check if every story has `passes: true`.
If so, reply with:
<promise>COMPLETE</promise>

Otherwise end your response normally. Work on ONE story per iteration. Do not commit;
the maintainer reviews and commits the whole run.
