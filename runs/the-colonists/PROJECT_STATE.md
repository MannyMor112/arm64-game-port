# PROJECT_STATE: The Colonists 1.9.25 -> ARM64 Linux -> Android (run 7)

First Unity (Mono) and first Vulkan game. **device-run** on a Galaxy S23. Updated 2026-12-23. Commercial game: no files, IR or APKs in this repository; it is a paid game, so the build 8 APK is not available for download; status on the [Recompiled Games site](https://mannymor112.github.io/recomp-games/#the-colonists).

## Target
| File | Facts |
|---|---|
| `UnityPlayer.so` (Unity 2021.3.45f2) | PIE, stripped, static SDL2 and FMOD; `.text` 25.4 MB; 6,727,576 instructions, 73,701 FDEs, 1,361 jump tables, 10,010 indirect calls, 3,783 `lock`, 14,850 AVX (behind CPUID), 286 LSDA |
| launcher | one-call stub at 0x200000 |
| Mono (Unity fork, Boehm GC) | JIT: replaced by a native ARM64 build |
| Managed | 188 DLLs, unchanged; 10,584 internal calls audited |
| Graphics | shaders for GLCore and Vulkan; textures DXT1/DXT5 |

## Decisions
| Decision | Choice | Why |
|---|---|---|
| Engine | static lift, 18 chunks, base 0x2000000000 | high window free in the Android app process |
| Mono | native ARM64, same fork and tag, Unity's GC options | JIT output cannot be lifted |
| Threads | one lifted-code lock, barging with a guaranteed turn | register model of rule 1; R30 |
| libgcc_s | lifted x86 image | C++ exceptions of the engine |
| Graphics | engine's Vulkan renderer on the native driver | no shader or texture conversion |
| Window, input, sound | built-in Xlib, ALSA -> AAudio, empty libudev | nothing of that exists on Android |
| Steam / EOS plug-ins | not lifted | not needed offline |

## Gates
| Gate | Status | Label |
|---|---|---|
| Instruction helpers against x86 | 64/64 groups identical | functionally tested |
| Native Mono thread test | PASS | functionally tested |
| Link | 0 undefined, 0 duplicates, no TEXTREL | linked |
| Start-up without graphics (Linux, then Android 14 bionic) | PASS | functionally tested |
| Menu, mission 1, sandbox, save + load (Linux, lavapipe) | PASS | functionally tested |
| x86 reference frames | not available: x86 game hangs under qemu after loading | open |
| Vulkan start-up under bionic, window-loss test | PASS | functionally tested |
| Tutorial with simulated fingers | steps 5-17 and 20 PASS | functionally tested |
| Gestures: 5 kinds x 4,000 untidy samples | 97.8-100 % understood | functionally tested |
| Galaxy S23 | builds 3-8 run; campaign tutorial played with touch; build 8 controls accepted by the owner | device-run |
| Frame rate on the device | not measured | open |

## Open
Long play, trains and map editor by touch, languages other than English in the touch tutorial.
