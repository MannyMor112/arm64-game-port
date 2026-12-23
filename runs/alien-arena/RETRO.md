# RETRO: Alien Arena 7.71.3, phases 0-6 up to device build 1 (2026-12-10 00:40 .. 02:55 UTC)

Run 5 of the skill (v0.7). First game that uses **raw Xlib/GLX + desktop OpenGL 1.x/2.x with GLSL 1.20**: no SDL, no
GLES backend. Device results are pending (build 1 delivered); folded into skill v0.13 (public repo) on 2026-12-23.

## Outcome
- ARM64 Linux (functionally tested): dedicated server log = x86; ERR_DROP -> longjmp recovery = x86; client menu,
  practice game vs bots in 3D (llvmpipe GLES2 via gl4es), 0 shader errors; sound (menu music) through OpenAL.
- Emulated Android 14 bionic from the APK (executed): 2/2 cases identical to x86.
- Delivered: `aa-apk-build1` (942 MB, sha256 61ee5622...), private prerelease.
- Time: ~2 h 15 min to the first device build (WZ: ~1.5 days). Top 3: (1) the "grey patches" render bug, ~1.5 h;
  (2) shader GLSL 1.20 -> ES gaps + gl4es link issues, ~30 min; (3) G7 bionic-only import bugs, ~15 min.

## For the skill (proposed v0.8 changes)
| Item | Type | Change |
|---|---|---|
| Raw X11/GLX games: implement Xlib + GLX on native SDL2 with the real LP64 Xlib structs (vendored headers); XWarpPointer must queue a MotionNotify; grab state = game/menu mode | procedure | 11 s1/s2 (new "X11 seam") |
| dlopen'd GL/AL (qgl/qal): virtual dlopen handles, dlsym -> THUNK slots; dlerror must be NULL on success | procedure + class | 11 s3, 06 (R: dlerror) |
| Desktop GL on GLES: gl4es, initialised after the SDL context, then FORCE a real re-bind (gl4es releases its probe context; SDL caches "current") | procedure + class | 11 s4, 06 (A: stale current context) |
| GLSL 1.20 -> ES: exact rewrites of the binary's shader text in a glShaderSource wrapper (mat3x4 -> vec4[], shadow samplers -> game's fallback path, implicit int->float, `ftransform ()`), counts logged | procedure | 11 s4 |
| gl4es 1.1.6 has 11 bugs that matter for real games: NULL shader buffer, varying names, link-time fog mode, vertex-only programs get a link-time fragment stage (1-4); texture state not refreshed while a program is bound (5); MAX_LEVEL ignored (6); glCopyTexImage2D size bookkeeping (7); RGBA copy from RGBX (8); blit temp texture filters (9); blit unit-0 restore index (10); glGenerateMipmap on a MAX_LEVEL 0 framebuffer texture (11). The blit path from the default framebuffer was completely broken (bloom + distortion). Patch scripts: `scripts/build_gl4es.sh`, `gl4es_patch4..11.py` | tool | 11 s4, scripts/ |
| setjmp/longjmp in lifted code via the exception frames (wrap _setjmp callers, longjmp -> interpreter continuation) | new capability | 03 s5, 06 |
| glibc vs bionic same-name different-ABI (`__fread_chk`) + static import-vs-provider diff before the rig | new class + gate | 06 (A), 04 G7 pre-check |
| Native DATA imports resolved in preinit must not dlopen libraries (libstdc++ init crashed) | new class | 06 (R) |
| Render-bug method: (1) run the LIFTED binary on desktop GL (`RECOMP_DESKTOP_GL`) to split CPU vs translation, (2) per-draw probe that reports the x86 call site + program + FBO that changes the bad pixels | debugging method | 05 |
| x86 reference for a desktop-GL X11 game: same X11/GLX shim compiled for x86 as LD_PRELOAD + gl_driver, Mesa desktop GL under qemu | oracle method | 04 G3D-3 |
| Random spawns defeat screenshot A/B; count pixels of a known colour instead, or find a deterministic view | method | 05 |
| glibc `_chk` object size -1 ("unknown") forwarded to a bionic non-chk function trips bionic FORTIFY (`vsnprintf` size > SSIZE_MAX): clamp in shims; static scan of `mov $-1,%rdx` before `__sprintf_chk` calls; G7 needs a client-path case | class + gate | 06 (A), 04 G7 |
| gl4es bug 5: fixed-function texture state not refreshed while a GLSL program is bound (vertex-only programs draw untextured) - patch 5; single-pixel draw probe found it in one run | tool + method | 11 s4, 05 |
| A/B by cvar is invalid when a preset/config re-sets the cvar after the command line: check the cvar's final value in the log | method | 05 |
| Phone UI: games that size fonts from the render height need a launcher "UI size" (+set font cvars) and the overlay must avoid the menu's content area | procedure | 08 s3 / 11 |
| Reproduce a weapon-triggered effect on the host: enable cheats, type console commands through the scripted input path, fire; scan frames for black regions | method | 05 |
| gl4es debugging loop: instrument gl4es with env-gated prints, one hypothesis per run; record wrong guesses (gl_TextureMatrix, MAX_LEVEL alone) | method | 05 |
| Games that silence stdout when it is not a TTY: report a TTY when the runtime log is active | class | 06 (A) |
| Hit effect: correct lifting, unusable on a phone; owner feedback after build 4. Default off, and the option has to cover the tint as well | class | 06 A42 |
| Config is written only on a clean quit; save it on the background event | class | 06 A41 |
| Package rename for Play broke every JNI name while all bundle checks passed (build 5) | class + gate | 06 A39, 04 GJ/GP |
| Back key at target API 36 | class | 06 A40 |
| Patch guard that never matched (patch 9 applied 4 times); emulated or missing compiler; release text with an old build number | process | 06 T33, T34, T36 |
| Google Play package | new reference + kit | 17, `kit/android-play/` |

## What the skill got wrong or did not say
- 11 s4 called desktop-GL games "unproven, gl4es"; it did not say gl4es needs patches nor that the game's GLSL needs
  rewriting before gl4es sees it.
- 04 had no static check that every import exists in bionic with the same ABI (would have caught 3 defects before G7).

## What the skill said that saved time
- WZ's whole pipeline reused nearly unchanged (Stage A, chunked lift, gen_link, resolver, interpreter, EH frames).
- Rule 14 (emulate from the APK): caught `__fread_chk`, `__fdelt_chk`, `__throw_length_error` before the phone.
- Rule 16 (diagnosis kit in build 1): log file, fatal handler, exit info, JNI gate all reused.
