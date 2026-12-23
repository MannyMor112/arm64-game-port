# PROJECT_STATE: Project Digimon Rumble Arena Remake v1.17 -> Android (run 8)

First runtime swap of a Windows Unity game. **device-run** on a Galaxy S23. Updated 2026-12-23. Fan-made game: no game files or APKs in this repository; build 6 is on the
[Recompiled Games site](https://mannymor112.github.io/recomp-games/#digimon-rumble-arena).

## Target
| Item | Facts |
|---|---|
| Engine | Unity 2021.3.45f2 (88f88f591b2e), Windows x64, Mono, URP, Direct3D 11; Burst is the only native plug-in and is dropped |
| Data | 19 GB unpacked; `resources.assets.resS` 16.7 GB (textures **and** mesh data); 8,135 Vorbis sounds, 43 videos |
| Game code | `Assembly-CSharp.dll` 7.0 MB, used unchanged |

## Decisions
| Decision | Choice | Why |
|---|---|---|
| Engine | Unity's own Android player, same version, Mono, `armeabi-v7a` | runs the shipped C# without lifting; 2021.3 has no 64-bit Mono player |
| Shaders | DXBC -> GLSL ES 3 with a patched HLSLcc, in Unity's own container layout | Windows build has D3D11 shaders only |
| Textures | ETC2; 3D and portraits capped at 256 px, menus 1024, logos 512 | download size and 32-bit memory |
| Sound, video | unchanged | Android plays them |
| Delivery | 55 MB APK + main and patch OBB (1.64 + 1.59 GB) by an in-app downloader | 2 GiB limit per archive; small updates |
| Game state for touch controls | extra assembly `PortBridge.dll` | no game DLL changed |

## Gates
| Gate | Status | Label |
|---|---|---|
| Objects: none emptied, only intended classes differ | PASS | functionally tested |
| Streams: every mesh, texture, sound, video readable; all but textures equal the PC bytes | PASS, 0 broken | functionally tested |
| Shaders link on Mesa | 16,661 of 17,464 in `resources.assets`; the rest are 595 VR-only and 208 mismatched particle variants | functionally tested |
| Sprites cover the same part of their texture | 10,932 of 10,932 | functionally tested |
| All 32 stages drawn offscreen from the converted data | full scenery | functionally tested |
| Downloader upgrade cases (old versions, partial, corrupt) | PASS | functionally tested |
| Galaxy S23, build 6 | menus and fights played; owner: "works great"; 846 MB PSS in a fight | device-run |
| Frame rate | not measured | open |

## Open
Frame rate, long sessions, every stage on the device; 8 MultiScaleVO (ambient occlusion) kernels and GenSdfRayMap are stubbed; low-resolution portraits,
battle faces and loading art; 3D textures have no mipmaps.
