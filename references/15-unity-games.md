# 15. Unity Mono PC Games -> Native Android (Runtime Swap + Offline Asset Transcoding)

When Phase 0 (`scripts/audit_pe_target.py`) reveals a **Unity** Windows build (`UnityPlayer.dll` + `MonoBleedingEdge/EmbedRuntime/mono-2.0-bdwgc.dll` + `<Game>_Data/Managed/Assembly-CSharp.dll`), **start with this runtime swap**. If the game also ships a **Linux** player with Vulkan shaders, compare with [16](16-unity-linux-lift.md): lift the engine, run Mono natively, keep all assets.

## 1. Why not simply recompile everything (corrected in v0.11)

Lifting **Mono** is a no-go. Lifting the **engine** is not: run 7 lifted `UnityPlayer.so`, replaced Mono by a native ARM64 build and reached device-run
([16](16-unity-linux-lift.md)). For a Windows player with D3D11 the points below still favour the swap.

1. **Mono JIT code generation:** Gameplay and render-pipeline scripts live in `Managed/Assembly-CSharp.dll` as platform-independent .NET CIL bytecode. At runtime, `mono-2.0-bdwgc.dll` allocates RWX pages and JIT-compiles x86/x86-64 machine code dynamically. Static lifting cannot translate code that only exists after JIT compilation; executing C# game logic through the x86 interpreter fallback is non-viable.
2. **PE32+ (AMD64) + D3D11/DXGI/URP:** Modern Unity Windows builds ship PE32+ (64-bit) with Direct3D 11 / DXGI and ~25–35 MB of engine `.text` across `UnityPlayer.dll` and `mono-2.0-bdwgc.dll`.
3. **Better native path exists:** If `<Game>_Data/Plugins/` contains **no third-party native Windows-only DLLs** (only `lib_burst_generated.dll`, which Unity falls back to managed C# for when removed), 100% of custom game logic is architecture-independent C# IL. You can port the game natively to Android without rebuilding the Unity project in Unity Editor by swapping in the **exact matching official Unity `AndroidPlayer`** and transcoding the shipped PC assets offline on ARM64 Linux.

## 2. Phase 0 Unity Intake

Check these four facts before committing:
1. **Exact Unity version + changeset:**
   ```sh
   strings UnityPlayer.dll | grep -E '[0-9]{4}\.[0-9]+\.[0-9]+[a-z][0-9]+_[0-9a-f]+' | head -n 5
   ```
   Example: `2021.3.45f2_88f88f591b2e`.
2. **Scripting backend:** `MonoBleedingEdge/` + `Managed/Assembly-CSharp.dll` = Mono (eligible for runtime swap). `GameAssembly.dll` = IL2CPP (not eligible for Mono swap without recompiling C#).
3. **Native Windows plugins:** Inspect `<Game>_Data/Plugins/x86_64/`. Only `lib_burst_generated.dll` (standard Unity Burst jobs) is safe to drop; third-party native plugins (Steamworks, FMOD Studio custom banks, Wwise, custom C++ DLLs) require Android `.so` equivalents or managed stubs.
4. **Asset audit (`UnityPy`):** Inventory `Shader` platforms (`4` = D3D11 DXBC, `9` = GLES3), `Texture2D` formats (`10`=DXT1, `12`=DXT5, `25`=BC7, `3`=RGB24, `4`=RGBA32), `AudioClip` compression (`1` = Vorbis, plays natively on Android FMOD), and `InputManager` axes/keys in `globalgamemanagers`.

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
> In Unity 2021.3, the official `mono` Android player ships `armeabi-v7a` (runs natively on AArch32-capable phones such as Galaxy S23). `arm64-v8a` requires the `il2cpp` backend (`Variations/il2cpp/Release/Libs/arm64-v8a/`).

## 4. Offline Asset Transcoding Pipeline (All Runs on ARM64 Linux)

### 4a. Shaders: D3D11 DXBC (`platform=4`) -> OpenGL ES 3.00 (`platform=9`) via Unity `HLSLcc`
Windows Unity builds strip GLES3 shader subprograms (`platform=9`) and ship only D3D11 DXBC (`platform=4`), AND strip the DXBC `RDEF` reflection chunk (moving reflection into `m_CommonParameters` and per-variant parameter blobs in `m_ParameterBlobIndices`).

1. Build `Unity-Technologies/HLSLcc` (`libhlslcc.so`) and the thin C wrapper `scripts/dxbc2gles3.cpp` (`libdxbc2gles3.so`).
2. For each `Shader` asset across **all** data files (`resources.assets`, `globalgamemanagers.assets`, `sharedassets*.assets`, `Resources/unity default resources`, `Resources/unity_builtin_extra`, `level*`):
   - Decompress the `platform=4` LZ4 `compressedBlob` segments.
   - Parse each per-variant parameter blob (`ver=202012090`):
     - Header: `ver`, `cb_count`, then CBs (`name`, `size`, `var_count`, each var has `name`, `unk`, `rows`, `cols`, `type`, `array_size`, `offset`, then `struct_count`), then `binding_count`:
       - `btype == 0` (Texture): **4 ints** (`0`, `tex_slot`, `sampler_slot`, `dim_flags`)
       - `btype == 1/2/3` (CB/Buffer/UAV): **3 ints** (`btype`, `slot`, `extra`)
       - `btype == 4` (Sampler): **3 ints** (`4`, `flags`, `bind_point`)
   - Merge with `m_CommonParameters`, synthesize a valid DXBC `RDEF` chunk (24-byte variable desc for SM4 `SHDR`, 40-byte for SM5 `SHEX`), and inject it into the DXBC container.
   - Translate with `HLSLcc` (`LANG_ES_300`, Unity's GLES3 flags, `ARB_explicit_attrib_location=0`, and replace `#define UNITY_SUPPORTS_UNIFORM_LOCATION 1` with `0` for GLES 3.00 compatibility).
   - Rewrite each DX11 subprogram (`ptype` 15/16/17/18 -> `4` `kShaderGpuProgramGLES3`), replace `programCode` with the UTF-8 GLSL ES 3.00 string, keep the BindChannels footer intact, LZ4-compress, and set `platforms = [9]` and `m_Platforms = [9]`.
3. **Gate `G_SHADER`:** Compile every translated GLSL ES 3.00 vertex and fragment subprogram using headless Mesa EGL (`EGL_PLATFORM=surfaceless LIBGL_ALWAYS_SOFTWARE=1`) + `libGLESv2.so` (`glCompileShader`). Log translated/compiled counts and failures in `DEVLOG.md`.

### 4b. Textures: PC DXT1/DXT5/BC7/Oversized RGBA32 -> Android ETC2 (`etcpak`)
Android GLES 3.0 mandates **ETC2** (`TextureFormat.ETC2_RGB = 45`, `ETC2_RGBA8 = 47`), whereas most Android GPUs do not support DXT1/DXT5/BC7. PC games also often ship huge uncompressed `.resS` blobs (>4 GB, exceeding zip32/32-bit `off_t` limits).

1. Run `scripts/unity_transcode_textures.py` on `resources.assets` and any `level*`/`sharedassets*`/`Resources/*` containing PC-compressed textures (`10, 12, 25, 28, 29`):
   - Decode via `texture2ddecoder` (`decode_bc1`, `decode_bc3`, `decode_bc7`, `unpack_unity_crunch`).
   - Cap max dimension (e.g. `--max-dim 1024`) with `PIL.Image.LANCZOS` and 4px block alignment for mobile VRAM/APK size.
   - Preserve `RGBA32` (`4`) for `m_IsReadable == True` or non-multiple-of-4 textures so C# `GetPixel()` calls never fail.
   - Encode to ETC2 RGB8 / RGBA8 via `etcpak` (`compress_etc2_rgb` / `compress_etc2_rgba`), deduplicating shared stream offsets and repacking a compact `.resS`.
2. **Gate `G_TEX`:** Verify 0 remaining PC-only textures (`10, 12, 25, 28, 29`), 0 transcoding errors, and all `m_StreamData` ranges in-bounds.

> [!IMPORTANT]
> Run texture transcoding **before** shader transcoding if both operate on the same `.assets` file (e.g. `resources.assets` and `unity default resources`), so texture repacking does not overwrite transcoded shaders.

### 4c. Platform & Graphics API Patching
Run `scripts/unity_patch_android.py <data_dir>`:
- `globalgamemanagers`: set `BuildSettings.m_GraphicsAPIs = [11]` (`OpenGLES3`) and `PlayerSettings.defaultInterfaceOrientation = 3` (landscape).
- `boot.config`: set `gfx-enable-gfx-jobs=0`, `gfx-enable-native-gfx-jobs=0`, `hdr-display-enabled=0`.
- Remove Windows `Plugins/x86_64/` (Burst falls back cleanly to managed C#).

## 5. Android Packaging, Touch Controls, and Diagnostics
1. Subclass `Activity` hosting `com.unity3d.player.UnityPlayer` in a `FrameLayout`.
2. Add a multi-touch `TouchControlsView` overlay mapped directly to the game's real `InputManager` keys (inspected in Phase 0), injecting `KeyEvent` via `mUnityPlayer.injectEvent(ev)` and passing non-button taps through to Unity UI.
3. Include Rule 16 diagnostics (`UncaughtExceptionHandler` writing to `getExternalFilesDir(null)`).
4. Package into `assets/bin/Data/` (and `StreamingAssets/` -> `assets/`), keeping `.resS`, `.resource`, `.so` **STORED** (for zero-copy `openFileDescriptor`/`pread` streaming) and `.assets` **DEFLATED** to keep the single APK compact.
   - **ZIP64 trap on 2–4 GiB APKs:** Python's `zipfile` defaults `ZIP64_LIMIT` to `2 GiB - 1`, which causes Android `zipalign` to fail (`Unable to open ... as zip archive`). For 2–4 GiB APKs, set `zipfile.ZIP64_LIMIT = (1 << 32) - 1` and `allowZip64=False` so standard ZIP32 is emitted.
5. `zipalign -p -f 4` and sign with `apksigner` (v2/v3 signatures for >2 GB APKs).
6. **Gate `G_APK`:** Verify `apksigner verify --verbose`, `aapt2 dump badging`, and check that all 5 Unity `.so`s are valid ARM ELF binaries and 0 D3D11 shaders / 0 DXT textures remain in the packaged APK.

## 6. Case Study: Project Digimon Rumble Arena Remake v1.17
- Unity `2021.3.45f2_88f88f591b2e`, MonoBleedingEdge, URP + Burst (no custom native plugins).
- Input PC data: 19 GB uncompressed (`resources.assets.resS` 16.44 GB), 180 total shaders (all D3D11 DXBC), 17,987 textures in `resources.assets`.
- **Gate `G_TEX`:** 17,987/17,987 textures in `resources.assets` transcoded with 0 errors (`5,639` `ETC2_RGB` + `12,113` `ETC2_RGBA8` + `235` kept as-is), shrinking `resources.assets.resS` from **16.44 GB → 675.2 MB** (24.3× reduction) using C-level `PIL.Image.getextrema()` opaque-alpha detection + `--max-dim 256`.
- **Gate `G_SHADER`:** All 180 shaders across `resources.assets`, `unity_builtin_extra`, `unity default resources`, `globalgamemanagers.assets`, and `sharedassets*` transcoded to `platform=9` (`gles3`). In `resources.assets`: **18,651 / 19,734** DXBC subprograms translated via `HLSLcc`, **17,338** compiled clean on headless Mesa GLES 3.00 (remaining failures were desktop-only `samplerCubeShadow` / VR `GL_AMD_vertex_shader_layer` / editor `Hidden/VoxelizeShader` variants, given valid minimal GLES3 fallbacks).
- **Gate `G_APK`:** Signed, zipaligned 2.7 GiB single APK (`build/android/project-digimon-v1.17-android.apk`), `apksigner verify` PASS (v2 + v3), built with Unity 2021.3.45f2 `AndroidPlayer` Mono `armeabi-v7a` + custom multi-touch `TouchControlsView` mapped to `InputManager` (`WASD`, `F/G/Space/H/Y`, `Q/E/Enter/Esc`). Label: **built & signed (host-verified; not yet device-run)**.
