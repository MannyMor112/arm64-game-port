# T. Toolchain / process incidents (prevent, do not just fix)
- **T1.** Function-global SSA name mapping in a fixer corrupted 1,246 + 43,035 sites (rule: function-scoped).
- **T2.** Non-idempotent fixer run twice (stacked clones, truncated calls).
- **T3.** In-place edit of gitignored files, then `git checkout` "restore" (no-op) -> corrupted corpus; regenerate.
- **T4.** Unnamed basic blocks after terminators shift slot numbering ("instruction expected to be numbered").
- **T5.** Brace counting inside string literals mis-assigned functions.
- **T6.** Killed background jobs leave partial outputs (ld -r merged 15/16 parts; truncated files).
- **T7.** Stale symbol maps / stale DEVLOG facts (re-derive after each link).
- **T8.** CI artifact storage quota blocked all uploads for 10+ hours; publish deliverables as release assets.
- **T9.** Stale rebuild script (predated ~15 passes); the chain must be documented in one place (02) and re-run.
- **T10.** CI configuration never parsed: an unquoted `: ` in a step name made the whole workflow invalid YAML, so it
  never ran and nothing reported it. Parse every workflow (`yaml.safe_load`) before committing. Related: a CI poller
  that filtered runs by a hand-typed timestamp spun for 2 h; key pollers on the commit SHA.
- **T11.** Claimed-but-unrecorded results: status files said "measured, see DEVLOG" for numbers that were never written
  there. Every number in a status table needs the DEVLOG entry with the command.
- **T12. Stage A does not scale**: full-detail capstone objects for 6.59 M instructions + a quadratic uncovered-range
  pass ran 32 h at 5 GB RSS and starved everything else. Stream into compact arrays, decode detail on demand
  (`projects/dwarf-fortress/scripts/stage_a_df.py`: 2.4 min). Budget memory before any whole-binary step.
- **T13. pyelftools reports `STB_GNU_UNIQUE` as `STB_LOOS`**: 90 locale facet ids looked native in the static linker.
  Treat binding 10 as GLOBAL.
- **T14. `pkill -f <pattern>` matched the agent's own shell** (the pattern was in its command line). Kill by PID.
- **T15. The emulated test passed the same value as the baked-in default**, so a broken lookup still "passed"
  (DF A24). Emulated app runs must use the installed layout: extract the APK (libs + assets) and use only those paths.
- **T16. Hand patch outside the reproducible chain**: a one-site IR fix (DF L30 at 0x20b585c) was applied to an
  intermediate that was later deleted; the -O0 object had it, the kept final IR did not, and the first rebuild
  (-O1) crashed at that site. Every fix must be a script step in the chain (DF: `fix_ea_index.py`); a rebuild from the
  kept IR at a second -O level is a cheap check that nothing lives only in old objects.
- **T17. The emulated app test ran a stale binary**: `emulate_app.py` without `APK=` ran an old build output (-O0 from
  hours earlier); two runs "tested" the wrong build. The app emulation must run only what is inside the APK being
  delivered (extract it), and print the sha256 of the binary it runs.
- **T18. A build script swallowed a compiler error and shipped stale code**: `javac ... | grep -v ... || true` hid a
  compile error; the APK was packed from the previous classes. Never pipe a compiler into a filter without checking
  its own exit status; clear the output directory first; check the product contains the new code (a string grep).
- **T19. Only the tested mode was emulated**: the scripted path (title -> embark -> fortress) passed; the owner chose
  another top-level mode (Adventurer) and the game crashed on a code path no test had touched (A22 correction). Before
  each device build, enter every top-level mode/menu the game offers in the emulated app at least once.

- **T20. Wrong sample format in my own analysis** (v0.7, WZ): openal-soft's wave writer produced float32
  (WAVE_FORMAT_EXTENSIBLE); I parsed it as int16 and reported constant "noise" in the campaign audio. Read formats
  from headers (`deliverables/pipeline-skill/scripts/wav_level.py`), never from what the config was supposed to set.
- **T21. Comparison-tool rabbit hole** (v0.7, WZ): getting Box64 to run the x86 game for a speed comparison hit
  missing wrapped symbols (unbound lazy GOT -> jump to an unrebased PLT address), then SIGILL inside Box64's own
  generated code. Time-box third-party engines (1 h), record "no number", never estimate one. Unbound-GOT symptom:
  `RIP` = small PLT offset of the game (e.g. 0x8d056) -> that library's wrapper lacks a symbol; run the x86 library
  emulated (`BOX64_EMULATED_LIBS`).
- **T22. Stage A layout assumption copied from the previous game** (v0.7, WZ): `stage_a_df.py` assumed 16-byte
  `.plt.got` stubs; WZ (PIE, `-z now`) has 8-byte ones. Read every stride from the section headers / first stub bytes.
- **T23. Device frame rate stuck at 60: the phone's power saving mode, not the port** (v0.7, WZ build 6, device-run;
  cause found 2026-12-10): the owner saw 60 FPS after both the 120 Hz display-mode request and a launcher VSync toggle.
  With Samsung power saving off, the same build ran at a steady 120 FPS, also at 2x game speed with fast camera moves.
  Samsung power saving limits the panel to 60 Hz, and Android may override `preferredDisplayModeId` for battery or
  thermal reasons. Steady 120 = the 120 Hz vsync cap, so the VSync-off path is still unverified. Rules: (1) before
  debugging a frame cap, ask the owner to turn off power saving / adaptive-refresh limits and to report the panel
  setting; (2) log the display mode the system actually granted (`Display.getMode()` after the request, and the refresh
  rate on every change), not only the one requested; (3) a game setting toggled in a launcher must still kill the game
  process and have the game log the value it applied.

- **T24. LLVM through qemu on an ARM64 host** (run 7): one chunk took 2,273 s, similar chunks natively 475-501 s. Only the lifter has to be x86.
- **T25. Wrong picture from an old software renderer** (run 7): lit surfaces nearly black with Mesa 22 lavapipe, correct with Mesa 25, same binary. Without a
  reference frame, change the renderer version before suspecting lifted code.
- **T26. The emulated run skipped what failed on the phone** (run 7): `-nographics` never opened Vulkan. Run the graphics start-up under bionic too, up to
  "0 devices"; it reproduced A32 at once.
- **T27. Input tested with perfect gestures** (run 7, S23 build 7): all in-game checks passed, the owner's two-finger slide was read as a map move. With late, uneven,
  shaking fingers only 18.7 % were understood; 99.0 % after the fix. Test recognisers with thousands of untidy gestures, without the game (1 s).
- **T28. Own crash dumps packed into the APK** (run 7): the runtime wrote them into the game folder. Exclude them, and compare the APK with a file list.
- **T29. A gate named after the goal checked only what the tool had touched** (run 8): `G_TEX` promised "all stream ranges in bounds" but looked at textures only. 5,749 meshes
  in the same file pointed past its end through five builds (U12). A gate must enumerate the consumers of a file, not the products of the script.
- **T30. The log the owner copied held only system chatter** (run 8, S23): window-manager lines filled the buffer. Filter by tag, merge the saved log, put build, memory and
  game state on top. Open: video decoder tags (`CCodec`, `Codec2`) still crowd it.
- **T31. Compile-only shader gate** (run 8): 17,338 programs compiled on Mesa and none could be used by the player, because the container was wrong (U8). Compare with a file
  the engine's own tools wrote.
- **T32. First plausible cause shipped as the explanation** (run 8, build 5): dark stripes were blamed on precision (U10, a real defect) while most of the scene was garbage
  geometry (U12). When a rendering fault has a plausible cause, still draw the scene offline before you name it.
- **T33. Patch guard that never matches** (run 5): "already applied" looked for text the patch did not write; the patch was applied 4 times. Write a marker `recomp patch N`
  and test for that marker. Rebuild once from a fresh tarball before a release.
- **T34. The compiler is not the one you think** (run 5): an x86 clang earlier in `PATH` ran under emulation, and the native one was a link into another project that had been
  deleted. Links took minutes instead of 5 s. Check `file $(readlink -f $(which clang-14))` at session start; never depend on another project's `tools/`.
- **T35. A/B test of an option that a preset resets** (run 5): the command line set it, a config file set it back. Check the final value in the game's log before you conclude.
- **T36. Release text names another build** (run 5): the in-app source offer still said build 5 in bundle 6. Derive the number; grep the previous number before building.
- **T37. Input state machines tested only by hand on the phone** (run 9, Hamsterball, four device rounds for tilt/menu UX): v1.0 failed `dlopen`, v1.1 had sensor clearing held buttons / cutout coord mismatch / tilt in menus, v1.2 had stale launch-pose calibration. All of these are deterministic state-machine cases reproducible in milliseconds on the host. Before an interactive build, run `templates/android-input/InputContractTest.java` (or its equivalent for your input glue) with synthetic sensor/touch sequences: sensor callback during held button, gameplay entry in a different pose, rotation change, tap between polls, and a no-input race baseline. Render the pad and test its hit map in a host layout test / Robolectric-free coordinate test at 16:9, 20:9 and with a cutout inset. Label the result functionally tested (host); phone rounds then test only what a host cannot (panel behaviour, touch hardware, feel).
- **T38. GitHub release asset over 2 GiB rejected with HTTP 422** (run 10, build 4): a stored 2.15 GB game-data zip failed to upload; GitHub's
  release-asset limit is 2 GiB (2,147,483,648 bytes). A deflated zip of the same files was 1.71 GB and uploaded. Deflate changes the member
  method and offsets, so regenerate `gamedata.txt` from the exact zip that is uploaded and rebuild the APK before publishing it.
- **T39. "2 skipped" in a differential test was the bug** (run 11): `bts [mem], reg` with a random 32-bit register faults in both engines, so the form was counted as skipped on every
  sample and never compared (W46). A form with no compared sample is untested: constrain its inputs, or fail the run. An image whose test crashes is untested too.
- **T40. A probe that could not have worked** (run 11): the control script was sent `keydown`, which it does not know and ignored, and "no breakpoint hit" was read as a result. Give every negative test a positive control in
  the same run (here: a key known to respond), and make the tool reject unknown commands.
- **T41. All levels without a GPU** (run 11): the APK's library under Android's linker, with drawing off, loads a level in 80 s instead of 200 s with software GL. Load every level in its own process, walk, shoot, and
  report crashes, unlifted targets, heap and CPU per frame (`multi-image/run_bionic.sh`). It finds missing code; it says nothing about the picture.
- **T42. A missing object is skipped and blamed on something else** (run 12): `link_host.sh` left out an image whose objects were incomplete and the link ended with undefined symbols of another part. One stale object was the cause. Skipping must be an error, and a compile script removes objects of chunks that no longer exist.
- **T43. The test ran the old program** (run 12): a compile error in an earlier step, the old binary still there, the old log still there: the run "reproduced" a bug that was already fixed. Delete the log and the screenshots before a run, and stop the script when the link fails.
- **T44. The reference is wrong** (run 12): Unicorn leaves OF, SF and AF unchanged after `fcomi`; the CPU clears them. `insn_diff.py` masks them. Check the manual before changing the lifter to match an emulator.
- **T45. "No crash" is not a pass** (run 12): after the fix of W85 the game no longer crashed, because the key press came too early and the save code never ran. Check the result itself: the file on disk, the picture, the log line.
- **T46. The Android emulator is not a phone** (run 12): an x86-64 image with ARM64 translation runs the real APK, but (1) `Os.setenv` does not reach the game, it has a second C library: also call `SDLActivity.nativeSetenv`; (2) `mrs cntvct_el0` is SIGILL; (3) `-gpu swiftshader_indirect` counts uniform blocks as vertex uniforms, so programs do not link and the picture is black: use `-gpu swangle_indirect`; (4) `adb exec-in tar` through `docker exec` hangs: `adb push`. Check which side is wrong before you change the port.
- **T47. An old save from a fixed bug** (run 12): a save written before W87 was fixed still carries the empty level name. Delete test saves after fixing anything that writes them.
- **T48. Same picture on the PC first** (run 12): a level that looked badly overexposed on Android was taken for a driver difference; the same input on the host build showed the same picture in a minute. Repeat the exact input on the host before you trace the phone's draws.
- **T49. A comparison that ran the same program twice** (run 12): the variable that names the binary never reached the container, so "old" and "new" were the same file and the fix looked useless. Print the path or hash of the program from inside each run, and expect the old one to show the fault.
- **T50. A patch that never reached the program** (run 12): a generated patch list lost the new line, the build said "rc=0" and the test passed for another reason. The zero seconds of compile time gave it away. After adding a patch, look for its symbol in the objects of every target (`grep -l after_ADDR build/.../*.o`).
- **T51. A report from the middle of a level** (run 12): "stuck behind an invisible wall" came with a screenshot, not a position, and finding the place by playing would have taken an hour. A game with a script engine already has the tools: call its interpreter from the frame hook with text from a file (`lua_dobuffer` of Lua 4 takes state, text, length, name) and write the results to the log. Listing every object with its position, moving the player and reading the position while a key is held then takes seconds. Edit the level name in a save to start in a level never reached. Play the scripted parts for real: jumping past a trigger leaves the wrong scenery loaded. The wall was the game's own, at a dead end where a loaded save puts the player.
