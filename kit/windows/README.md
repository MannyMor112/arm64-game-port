# kit/windows - i386 Windows PE runtime side (run 6b, Far Cry 3)

Snapshot of the scripts and runtime the Windows i386 workflow (references/14) was built with. They are written for
one target (Far Cry 3's `farcry3.exe` + `FC3.dll` at base 0x10000000) and carry its constants in `w32_shims.py`,
`gen_img32.py` (load bases, stub window) and `android/build_apk.sh` (paths, package name `org.recomp.fc3`).

**For a D3D9 game start from [`d3d9-game/`](d3d9-game/README.md), a newer and complete set.**

- `scripts/`: `analyze_pe.py` (Stage A), `lift_pe.py` (capstone i386 -> post-pass IR), `gen_globals32.py`,
  `gen_img32.py`, `gen_crt.py` (MSVCR/MSVCP shims from the import list), `gen_unlifted.py`, `fix_ir.py`,
  `fix_labels.py`, `fix_entry.py`, `derive_arity.py`, `w32_shims.py`, `build32.sh`.
- `src/`: `rt32.c` (arena, multi-image loader, estack, TEB, crash handler), `imports32.c` (trampolines, resolver),
  `helpers32.c` (flags, div, strings, x87, SSE), `w32.h`, `w32/*` (kernel32, user32, shlwapi, d3d9 COM thunks,
  util, crt_rt).
- `tests/`: `arith.c` + `oracle.c` + `run_diff.sh` (40/40 differential semantics test).
- `android/`: bounded bionic build (`JOBS=3`), APK packaging, Activity (exec'd process, log + Share log).

Not yet in this kit: the D3D9 -> GL translation (device is stub-backed) and the game data packaging.
