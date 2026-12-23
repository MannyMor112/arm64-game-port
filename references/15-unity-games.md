# 15. Unity Mono PC Games -> Native Android (Runtime Swap + Offline Asset Transcoding)

When Phase 0 (`scripts/audit_pe_target.py`) reveals a **Unity** Windows build (`UnityPlayer.dll` + `MonoBleedingEdge/EmbedRuntime/mono-2.0-bdwgc.dll` + `<Game>_Data/Managed/Assembly-CSharp.dll`), **start with this runtime swap** (device-run in run 8, Galaxy S23). If the game also ships a **Linux** player with Vulkan shaders, compare with [16](16-unity-linux-lift.md): lift the engine, run Mono natively, keep all assets.

## 1. Why not simply recompile everything (corrected in v0.11)

Lifting **Mono** is a no-go. Lifting the **engine** is not: run 7 lifted `UnityPlayer.so`, replaced Mono by a native ARM64 build and reached device-run
([16](16-unity-linux-lift.md)). For a Windows player with D3D11 the points below still favour the swap.

1. **Mono JIT code generation:** Gameplay and render-pipeline scripts live in `Managed/Assembly-CSharp.dll` as platform-independent .NET CIL bytecode. At runtime, `mono-2.0-bdwgc.dll` allocates RWX pages and JIT-compiles x86/x86-64 machine code dynamically. Static lifting cannot translate code that only exists after JIT compilation; executing C# game logic through the x86 interpreter fallback is non-viable.
2. **PE32+ (AMD64) + D3D11/DXGI/URP:** Modern Unity Windows builds ship PE32+ (64-bit) with Direct3D 11 / DXGI and ~25–35 MB of engine `.text` across `UnityPlayer.dll` and `mono-2.0-bdwgc.dll`.
3. **Better native path exists:** If `<Game>_Data/Plugins/` contains **no third-party native Windows-only DLLs** (only `lib_burst_generated.dll`, which Unity falls back to managed C# for when removed), 100% of custom game logic is architecture-independent C# IL. You can port the game natively to Android without rebuilding the Unity project in Unity Editor by swapping in the **exact matching official Unity `AndroidPlayer`** and transcoding the shipped PC assets offline on ARM64 Linux.

## 2. Phase 0 Unity Intake

Check these five facts before committing:
1. **Exact Unity version + changeset:**
   ```sh
   strings UnityPlayer.dll | grep -E '[0-9]{4}\.[0-9]+\.[0-9]+[a-z][0-9]+_[0-9a-f]+' | head -n 5
   ```
   Example: `2021.3.45f2_88f88f591b2e`.
2. **Scripting backend:** `MonoBleedingEdge/` + `Managed/Assembly-CSharp.dll` = Mono (eligible for runtime swap). `GameAssembly.dll` = IL2CPP (not eligible for Mono swap without recompiling C#).
3. **Native Windows plugins:** Inspect `<Game>_Data/Plugins/x86_64/`. Only `lib_burst_generated.dll` (standard Unity Burst jobs) is safe to drop; third-party native plugins (Steamworks, FMOD Studio custom banks, Wwise, custom C++ DLLs) require Android `.so` equivalents or managed stubs.
4. **Asset audit (`UnityPy`):** Inventory `Shader` platforms (`4` = D3D11 DXBC, `9` = GLES3), `Texture2D` formats (`10`=DXT1, `12`=DXT5, `25`=BC7, `3`=RGB24, `4`=RGBA32), `AudioClip` compression (`1` = Vorbis, plays natively on Android FMOD), and `InputManager` axes/keys in `globalgamemanagers`.

5. **What streams from each `.resS`:** list every `m_StreamData` / `m_Resource` reference by object class. A `.resS` holds mesh vertex data and cubemaps
   as well as textures (U12). Also note sprite counts, 3D textures and which shaders are VR- or editor-only.

## 3. Acquire the Exact Matching Official `AndroidPlayer`

Unity hosts every version's Android Build Support on its public CDN using the changeset from `UnityPlayer.dll`:
```sh
curl -sL "https://download.unity3d.com/download_unity/<CHANGESET>/unity-<VERSION>-linux.ini" | grep -A 8 '\[Android\]'
```
Download the `.pkg` (xar + cpio.gz — extractable on Linux ARM64 with Python `zlib` + `cpio`, no macOS/Windows needed) and verify its MD5 against the `.ini`.

Extract from `Variations/mono/Release/`:
- `Classes/classes.jar` (`com.unity3d.player.UnityPlayer`)
- `Libs/armeabi-v7a/libmain.so`, `libunity.so`
- `MonoLibs/armeabi-v7a/libmonobdwgc-2.0.so`, `libmono-native.so`, `libMonoPosixHelper.so`

> [!NOTE]
> In Unity 2021.3, the official `mono` Android player ships `armeabi-v7a` (runs natively on AArch32-capable phones such as Galaxy S23). Phones that dropped 32-bit support cannot run it: check the owner's phone (`getprop ro.product.cpu.abilist32`) before starting. `arm64-v8a` requires the `il2cpp` backend (`Variations/il2cpp/Release/Libs/arm64-v8a/`).

Also take from the same packages:
- `Variations/mono/Managed`: the **Android** `UnityEngine.*Module.dll`. They differ per platform. The class library (`mscorlib`, `System.*`) must be the Linux
  one (`unityjit-linux` from the Linux editor archive); the Windows one calls kernel32. Game DLLs stay unchanged (`unity_swap_managed.py`, U2).
- `Data/unity default resources`: Unity's own Android file, stored at the **Data root**. Never ship a converted desktop copy (U7). It is also the reference
  for the shader layout (4a).

## 4. Offline asset pipeline (ARM64 Linux; code and order in [`kit/unity-swap/`](../kit/unity-swap/README.md))

### 4a. Shaders: D3D11 DXBC -> GLES3, in Unity's own layout
Valid GLSL is not enough. The player also reads the container around it, so **match what Unity itself writes** for Android (U8). Facts, checked against Unity's
own Android `unity default resources`:
- One program per variant holds both stages: `progVertex` has it, `progFragment` is empty, `stageCounts` is `[1]`. Pair vertex and fragment variants by keywords.
- Constant buffers are flattened to plain uniforms; only `UnityInstancing*` stay uniform blocks. This needs the small patch to HLSLcc (`tools/hlslcc.patch`).
- Program entries have zeroed statistics, a source channel mask and no bind-channel list. Parameters are per-variant blobs, fragment buffers first.
- Windows builds strip the DXBC `RDEF` chunk. Rebuild it from `m_CommonParameters` and the parameter blobs (version 202012090: texture bindings have
  4 ints, all others 3), and take the real texture dimension from the `dcl_resource` tokens in the bytecode.

Then correct what a pure translation leaves behind:
- **Precision:** DXBC has none and HLSLcc guesses `mediump`. Emit `highp` everywhere (U10). Mesa ignores precision, so no host test shows this.
- **Depth direction:** D3D11 code assumes reversed Z. Fix cascade weights, fog depth and screen-space shadow depth (U11).
- Compute kernels that need image formats GLES 3.1 lacks are stubbed. List them, and find out which effect asks for them.

**Gate `G_SHADER`:** (1) convert Unity's own built-in shaders and compare headers, tails and requirement flags with Unity's Android file; (2) compile **and link**
every program on headless Mesa; (3) explain every failing group by name. Run 8: 16,661 of 17,464 link; the rest are 595 VR-only and 208 mismatched
`Particles/Standard Surface` variants.

### 4b. Textures: BC / oversized RGB -> ETC2
1. `unity_transcode_textures.py` with a size cap. It keeps readable textures as RGBA32 (`GetPixel`) and carries every non-texture stream over (U12).
2. A cap changes more than sharpness: sprite rects are in texture pixels. Run `unity_scale_sprites.py` afterwards (U9).
3. Choose caps **by use**, not one number: menus and HUD about 1024, logos 512, 3D surfaces by memory. 256 for everything made the menus unreadable.
4. If the GPU family is fixed and reads BC formats (Adreno 740 does), ask whether to convert at all.

**Gate `G_TEX`:** no PC-only formats, no errors, `check_sprites.py` clean.

### 4c. Whole-file gates (run after every rewrite of any data file)
| Gate | Check | Would have caught |
|---|---|---|
| `G_OBJ` | `audit_objects.py`, `compare_objects.py`: no emptied or out-of-range object, only the intended classes differ | U1 |
| `G_STREAM` | `check_streams.py`: **every** streamed reference of **every** class is readable; mesh, sound and video bytes equal the PC data | U12 |
| `G_SCENE` | `render_stage.py` for every level, and look at the pictures | U12 in one minute |

### 4d. Platform patching
`unity_patch_android.py`: `m_GraphicsAPIs = [11]`, landscape, shader defines 4 -> 9, target platform id 13 in **every** serialized file (U5), graphics jobs and HDR off.
UnityPy reads lazily: serialise to memory, check, then replace the file (U1).

## 5. Packaging: small APK, data in OBBs
- The 32-bit player seeks with a signed long: **each archive < 2 GiB** (U4). Use main + patch OBB. `.resS`, `.resource` and `.so` STORED; `.assets` over 1 MiB as
  1 MiB `.splitN` pieces.
- `unity_obb_guid` must be at the OBB's zip **root** and at `assets/unity_obb_guid` in the APK, with `useObb` in `settings.xml` (U3).
- Archives are searched last-mounted-first: an OBB file overrides the APK's. Changed data belongs in the OBB (U13). `Managed/`, `ScriptingAssemblies.json` and
  `RuntimeInitializeOnLoads.json` are read from the APK.
- **Updates:** append changed entries and a new central directory to the old OBB (`update_main_obb.py`). The phone keeps the old bytes and fetches the rest: 5.6 to
  390 MB per build instead of 3.2 GB. Append changed objects at the end of `.assets` files too, or every later split changes.
  Run the real downloader class on the host through all upgrade cases (each old version, partial, corrupt, offline) before a release.
- **Required resources:** the `UnityPlayer` constructor looks up the string `game_view_content_description` and the id `unitySurfaceView`; without the string the app
  dies at once (U16). Compile `res/values/` with `aapt2`.
- **Mono config:** copy `MonoBleedingEdge/etc/` to `assets/bin/Data/Managed/etc/`.
- Download the data in a `dataSync` foreground service, so it continues when the screen is off.
- Same signing key and a higher version code for every build. Tell the owner not to uninstall; that deletes the data. Back up the key.

## 6. Input, screen shape and the owner's feedback loop
- Synthetic key events need `SOURCE_KEYBOARD` and a real device id; source 0 is dropped (U6).
- Read the game's input actions: a second player's keys can be what a menu is waiting for (U15).
- `CanvasScaler` with match-width crops the top and bottom on a 19.5:9 phone. Host the Unity view at the game's own aspect ratio (U14).
- **Ask the game for its state without changing its DLLs:** a small extra assembly, listed in `ScriptingAssemblies.json` (type 16) and
  `RuntimeInitializeOnLoads.json`, runs at start-up and calls Java. Run 8 uses it to show arrows in menus and a stick in fights. Keep the default usable when it
  never reports.
- The owner must be able to reach the log **from inside the game** (button + back gesture, copy and share). Filter system chatter: the first copied log held only
  window messages (T30). The video decoder is the next noisy tag.

## 7. Order of work that run 8 should have had
Intake with stream census -> managed swap -> shaders against Unity's own file -> textures + sprites -> `G_OBJ`, `G_STREAM`, `G_SCENE` -> OBB pair and downloader
cases -> device build 1 with crash report, saved log and LOG button. Case study: [10](10-case-studies.md) H. Bug classes: [06](06-bug-classes.md) U.
