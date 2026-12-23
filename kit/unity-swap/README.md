# kit/unity-swap: Windows Unity (Mono) game -> native Android, without the Unity project (run 8)

Unity's own Android player runs the shipped C# code; the shipped assets are converted offline on Linux. Procedure and reasons:
[reference 15](../../references/15-unity-games.md). Device-run with Unity 2021.3.45f2 (Project Digimon Rumble Arena Remake, Galaxy S23).
This is the run's code, not a turnkey build. Rename the Java package `com.draco74.projectdigimon`, the class `DigimonActivity`, the OBB
version numbers and the release URL in `ObbDownloader.java`, and make your own OBB GUID.

Layout expected by the scripts (copy this folder into the project root):
`input/` PC game and Unity packages, `build/android_data/` converted data, `tools/` built converter. None of them may be committed.
Python: `UnityPy etcpak texture2ddecoder lz4 numpy Pillow` (`moderngl` for `render_stage.py`).

## Scripts, in the order they run
| File | What it does | Reuse |
|---|---|---|
| `scripts/unity_transcode_textures.py IN OUT --max-dim N` | BC/RGB -> ETC2, new small `.resS`. Keeps meshes, cubemaps and 3D textures that stream from the same file (U12) and fails on any dangling reference | Unity 2021.3 |
| `scripts/unity_restore_streams.py ORIG_DIR TARGET_DIR` | repair for a data set already broken by U12, without redoing the textures | repair only |
| `scripts/unity_scale_sprites.py ORIG TARGET` | sprite rects follow the shrunk textures (U9) | any |
| `scripts/unity_restore_textures.py ORIG TARGET LIST.json` | chosen images (menus, HUD) again at a higher size | any |
| `tools/build_shader_tools.sh` | fetches Unity's HLSLcc at a fixed commit, applies `hlslcc.patch`, builds converter and Mesa link checker (26 s on 2 cores) | any |
| `scripts/unity_shaders_gles3.py ORIG TARGET [--dry]` | D3D11 shaders -> the exact GLES3 layout Unity's own Android build has (U8, U10, U11); every program is linked on Mesa | Unity 2021.3 blob version 202012090 |
| `scripts/unity_patch_android.py DATA_DIR` | graphics API, platform id 13, boot.config; refuses to write emptied objects (U1, U5) | any |
| `scripts/unity_swap_managed.py SRC ENGINE BCL OUT` | Android engine DLLs + Linux class library, game DLLs kept (U2) | any Mono game |
| `scripts/build_port_bridge.sh DOTNET_DIR` | compiles `android/managed/PortBridge.cs` and registers it; no game DLL is changed (15 s6) | edit the C# |
| `scripts/build_split_obbs.py` | main + patch OBB, each < 2 GiB, big assets in 1 MiB splits (U3, U4) | first release |
| `scripts/update_main_obb.py DATA OLD NEW` | next OBB = old bytes + changed entries, so players fetch only the difference | every later release |
| `scripts/build_lightweight_apk.sh` | APK of about 55 MB: player, DLLs, first scene, downloader | rename |

## Checks (`ORIG=<PC data dir> TARGET=<Android data dir>`)
| File | Question it answers |
|---|---|
| `checks/audit_objects.py FILE...` | is any object empty or outside its file? (U1) |
| `checks/compare_objects.py` | did only the object classes change that were meant to change? |
| `checks/check_streams.py` | can every mesh, texture, sound and video still be read, and do all but the textures equal the PC bytes? (U12) |
| `checks/check_sprites.py` | does every sprite show the same part of its picture? (U9) |
| `checks/render_stage.py LEVEL OUT.png` | what does the level look like? Look at every one before a device build |

## Android side
`DigimonActivity` (16:9 view, saved Unity log, crash report on the next start, LOG menu with copy/share), `TouchControlsView` (arrows with repeat in
menus, stick in fights, player 1/2 switch), `ObbDownloader` + `ObbDownloadService` (resume, SHA-256, reuse of the previous OBB, foreground notification).
