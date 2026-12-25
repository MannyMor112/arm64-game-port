# Improving this skill: the run -> retro -> fold-in loop

## 1. Running the skill on a new game
1. Copy `templates/PROJECT_STATE.md` into the new project repo and fill the decisions table (01, section 6) before lifting.
2. Keep `DEVLOG.md` with one entry per finding (`templates/DEVLOG_ENTRY.md`). Every entry names: label, evidence,
   the bug-class ID from 06 (or `NEW`), and the command that reproduces it.
3. At the end of each phase write `RETRO.md` (`templates/RETRO.md`).

## 2. Folding a run back in (do this before starting the next game)
For every RETRO item decide one of:
- **Existing class, new instance**: add the instance count and game name to the class in `references/bugs/`; if detection
  was slow, add or improve its scanner.
- **New class**: append to `references/bugs/<group>.md` with the next free ID (`python3 scripts/bugs.py --next L`); fields: symptom, cause, detect,
  fix script, scale, game. Never renumber. Then `scripts/bugs.py --index`. An L class also gets a function in `tests/fixture/mini.c`.
- **Procedure change**: edit the phase table in SKILL.md and the gate list in 04; if a gate let a bug through,
  strengthen the gate first.
- **Game-specific**: put it in 10 (case studies), not in the generic files.
- **Tool generalization**: if a script had to be edited for the new game, make it take the value as an argument or
  from a project config, keep `project.json` the only place with addresses.
Run `python3 tests/check_repo.py` and `python3 tests/run_e2e.py`. Then bump the version in SKILL.md, README.md and docs/index.html and add a CHANGELOG entry (what changed, which run it came from).

## 3. Quality bar for the skill text
- Every claim carries a label and comes from a DEVLOG entry; no "works".
- Generic files must not contain game-specific addresses except as clearly marked examples.
- Keep SKILL.md short (procedure + rules + index); details belong in references.
- A new agent should be able to start Phase 0 from SKILL.md and 01 alone.

## 4. Known improvement backlog (priority order, updated in v0.7 after run 4, Warzone 2100)
1. Device FPS method: power saving off (T23), then an uncapped run (vsync off, verified in the game's own log) on a fixed scene, warm, repeated;
   then a Box64-on-Android comparison of the same scene if the owner wants "faster than emulation" on the phone.
2. Generalize the 3D seam into the skill's `scripts/`: `gen_sdl_dynapi.py` + `gen_gl_thunks.py` + `src/sdl_dynapi.c`
   + `src/gl_thunks.c` as a reusable kit (today they live in `projects/warzone2100/`, constants in `wzconf.py`).
3. Exceptions: a test for throws across cleanup-only frames; `longjmp` from lifted code (DF).
4. ARM64 apitrace build for a full G3D-2 diff; Vulkan and desktop GL are done (runs 7 and 5), but without a frame diff against x86.
5. Frame-condition waits in scripted play (wait for a frame hash/pixel before the next input) instead of timed scripts;
   an emulated-app "visit every mode" script per game (T19).
6. Link and Android scripts that read `project.json` (the analysis, lift and generator scripts do since v0.15).
7. Reduce estack-audit false positives in chunked builds so L6 can be a hard gate again.
8. Touch: gesture tuning knobs exposed in the launcher (pan speed, twist direction) so the owner can tune without a
   build; gamepad support through SDL's GameController API.
9. Inline the instruction helpers into `-O2` chunks (`kit/unity-mono/scripts/helpers_ae.py`); measure frame rate and `col_perf.c` on a device.
10. `tests/`: cover SSE, x87, exceptions, TLS and the interpreter; a fixture for `kit/windows`.
Done in v0.3-v0.7: project config + single driver, reproducible chain, class fixes in the chain, L6/L21 gates, L12
jump tables, `-O1` parity, register model for threads (lock, R13), fair lock (R19), audio-thread callbacks on Linux,
chunked lift, lifted C++ runtime, native-speed bionic rig, FMOD-on-SDL_mixer audio, exec'd-process Android SDL
without JVM, DF device run with touch controls, `-O1` for chunked builds, 3D spike + GLES game on the device, C++
exceptions, benchmark against emulation, device-build-1 diagnosis kit, JNI gate, generic `scripts/`.
