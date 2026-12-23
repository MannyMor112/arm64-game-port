# 16. Unity Mono (Linux player): lift the engine, run Mono natively

Proven by run 7 (The Colonists 1.9.25, Unity 2021.3.45f2): **device-run on a Galaxy S23**, campaign tutorial played with touch
controls. Code: [`kit/unity-mono/`](../kit/unity-mono/README.md). Record: [`runs/the-colonists/`](../runs/the-colonists/RETRO.md).

## 1. Which Unity path?
| | A. Runtime swap ([15](15-unity-games.md)) | B. Lift the engine (this file) |
|---|---|---|
| Input | Windows or Linux player, Mono | **Linux** player (`UnityPlayer.so`), Mono |
| Engine | Unity's official Android player of the same version | the shipped engine, recompiled |
| Shaders, textures | must be transcoded (DXBC -> GLES, BC -> ETC2) | **unchanged**, if the build ships Vulkan shaders and the GPU reads BC textures (log it; Adreno 740 does) |
| Work | asset pipeline, 32/64-bit plugin questions | about 6.7 M instructions to lift, Mono bridge, window/sound seams |
| Proven | device-run (run 8): menus and fights | device-run (run 7) |
| Take it when | only a Windows build exists; Unity's Android player of the exact version is available; you run the whole-file gates of 15 s4c | the Linux build has Vulkan shaders, or path A breaks materials |
IL2CPP (`GameAssembly.so`) has no JIT: path B without the Mono part should fit (*unproven*).

## 2. The idea
The JIT makes code at run time, so lifted Mono could not run its own output. Therefore:
- **Lift** `UnityPlayer.so` (chunked, 02 s3c) and the x86 `libgcc_s`. The launcher is a one-call stub.
- **Mono: native ARM64**, built from Unity's Mono fork at the tag of the engine version. The JIT then emits ARM64.
- **Managed DLLs: byte-identical** from the shipped game. The game's own source is never compiled.
- Steam/EOS plug-ins: leave out, see what offline play asks for.

## 3. Phase 0 checks
1. Version string in `UnityPlayer.so`; Mono or IL2CPP; graphics APIs in BuildSettings (21 = Vulkan); shader platforms; texture formats.
2. `scan_icalls.py`: internal calls with by-value structs or more than 8 FP arguments. UnityEngine's had none, so one generic thunk does it.
3. An x86 reference may not exist: qemu-user needed a preload that strips `MAP_32BIT` (JIT jumps over 2 GB), skipped the software Vulkan device, and
   hung after loading. Then say so in PROJECT_STATE and rely on helper tests, the game's own logs, save/load and pictures.
4. On an ARM64 host run LLVM natively; only the lifter needs qemu (T24: 2,273 s for one chunk, similar ones 475-501 s natively).

## 4. Mono bridge rules
- Take the **GC configure options from Unity's `build.pl`**, not the defaults (R29). Run `tests/mono_threads` before the first engine run.
- Mono opens `libmono-native.so` by absolute path: it finds the x86 file. Register a fallback loader.
- Emulated stacks and the register bank are GC roots. A thread that holds the lifted-code lock must not be suspended (R28).
- Bool results of internal calls: only the low byte counts (R34).
- `mono_gc_wbarrier_*` and other calls of a few instructions keep the lock (R33). That and R31/R32 took the CPU time per frame from about 42 to
  24 ms on ARM64 Linux (machine load differed; not a benchmark).

## 5. Seams under static SDL and FMOD
Built-in Xlib with a minimal window manager (`_NET_SUPPORTING_WM_CHECK`, or SDL waits for ever), GLX that only answers visual queries, ALSA -> AAudio,
and **libudev without devices** (A33). Vulkan: translate `VK_KHR_xlib_surface`; map the versioned soname (A32); own the surface-loss path (A34).

## 6. Change behaviour without changing the game's files
Engine functions reach C# through named internal calls. The bridge sees each registration, so it can wrap one:
- **Bigger UI:** multiply `Canvas.set_scaleFactor`; measure open windows and lower the factor until they fit. Test at the phone's exact resolution:
  at 1080 lines the scaler's result was 1.0 and it skipped the call.
- **Settings:** answer the first `PlayerPrefs.GetInt` for the quality level.
- **Game state for touch:** read managed fields through the Mono embedding API (mode, pointer over UI, open windows).
- **Tutorial steps that wait for keys:** answer only the tutorial's own question. A key reported as held also reached the camera, which turned by itself.
- Texts live in the localisation object inside `resources.assets`; a CSV next to it may be only a template. Check which one the game reads.
Touch design for such games: [08](08-threads-display-input.md) s3b.

## 7. Gates in order
helper tests -> Mono thread test -> headless to the game's last load step -> menu picture -> mission, save, load -> headless under bionic ->
**Vulkan start-up under bionic** (T26) -> window-loss test -> slow-wake-up lock test (R30) -> gesture statistics (T27) -> device.
