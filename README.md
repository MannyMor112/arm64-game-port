<div align="center">

<img src="docs/assets/logo.svg" width="88" height="88" alt="">

# arm64-game-port

**An agent skill that ports closed-source x86-64 Linux and Windows games to ARM64 Linux and Android by static recompilation.**<br>
Lifted to LLVM IR, repaired by a pass chain, compiled for AArch64 and checked against the original binary at every step. Not an emulator.

[![Skill version](https://img.shields.io/badge/skill-v0.17-0d9488)](CHANGELOG.md)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)
[![Games ported](https://img.shields.io/badge/games%20ported-10-success)](runs/)
[![PRs welcome](https://img.shields.io/badge/PRs-welcome-brightgreen)](CONTRIBUTING.md)

[**Website**](https://mannymor112.github.io/arm64-game-port/) ·
[**Downloads**](https://mannymor112.github.io/recomp-games/) ·
[**Quick start**](#quick-start) ·
[**SKILL.md**](SKILL.md) ·
[**Results**](#results) ·
[**Contributing**](CONTRIBUTING.md)

</div>

---

## Why this exists

ARM64 machines and phones are everywhere, but many games only ship as x86 Linux or Windows binaries with no source.
Emulators such as qemu or Box64 translate at run time and pay for it on every frame. This skill gives an AI coding
agent a **tested, gated procedure** to translate the game once, ahead of time, into native AArch64 code, and to
**prove** that the result behaves like the original.

- **Static recompilation:** machine code → LLVM IR → a chain of IR repair passes → AArch64, plus a small runtime
  (loader, indirect-jump resolver, x86 → AAPCS64 adapters, fair lifted-code lock).
- **Safe fallback:** code paths the lift missed go to a built-in x86 interpreter, never to a crash.
- **Differential gates:** help output, logs, configs, savegames, replays and rendered frames are compared with the
  shipped x86 binary before the agent may move on.
- **Android delivery:** bionic shims, an emulated-Android CI rig, SDL video, GLES 3D and touch controls in an APK.
- **Accumulated experience:** 22 hard rules, 8 gated phases and 200+ catalogued bug classes with detection and fix
  scripts, all taken from real runs.

## Results

Every rule in the skill comes from porting a real game. Each result carries a
[verification label](#verification-labels). Device results come only from a human's own run on the phone.

| # | Game | What made it hard | Furthest point reached |
|---|---|---|---|
| 1 | OpenTTD 15.3 | First whole-binary lift, Android process model | **device-run** on a Galaxy S23 (video + touch) |
| 2 | Chocolate Doom 3.1.1 | Stripped PIE, PIC jump tables, audio thread | **functionally tested**: 41/41 oracle cases; plays in-app on the S23 |
| 3 | Dwarf Fortress Classic 53.17 | 34 MB C++, 6.59 M instructions, lifted x86 libstdc++ | **device-run**: fortress + adventure mode on the S23 |
| 4 | Warzone 2100 4.3.3 | First 3D game: static SDL2 seam, GLES3 thunks, C++ exceptions | **benchmarked**: 1.64× less CPU than qemu emulation; plays in 3D on the S23 with sound and touch |
| 5 | Alien Arena 7.71.3 | Raw X11/GLX, desktop GL 1.x/2.x, GLSL 1.20 | **device-run**: practice matches against bots in 3D on the S23 with sound and touch ([download](https://github.com/MannyMor112/recomp-games/releases/download/games-v1/alien-arena-recomp-build6.apk)) |
| 6 | Serious Sam II (2005 Demo 2) | First Windows PE32/i386 game: 14 DLLs, Direct3D 9 → GLES 3, DirectSound → AudioTrack | **device-run**: Greendale plays in 3D on the S23 (Adreno 740, S3TC) with sound and fullscreen FPS touch controls ([download](#download-the-ported-games)) |
| 7 | The Colonists 1.9.25 | First Unity (Mono) game: 6.7 M instruction engine, native ARM64 Mono, Vulkan | **device-run**: campaign tutorial on the S23 with touch controls made for phones; frame rate not measured yet (paid game: no download) |
| 8 | Project Digimon Rumble Arena Remake v1.17 | First Windows Unity game: Unity's Android player swapped in, 178 Direct3D 11 shaders and 19 GB of data converted | **device-run**: menus and fights on the S23 with touch controls; frame rate not measured yet ([download](https://github.com/MannyMor112/recomp-games/releases/download/digimon-v1.17-build1/project-digimon-v1.17-android-build6.apk)) |
| 9 | Hamsterball 3.6.B | Reloc-stripped static-CRT PE32, Direct3D 8 → GLES 3, DirectSound 8, tilt + on-screen menu pad | **device-run** on an ARM64 phone: menus, 3D race and menu pad (v1.2); v1.3 tilt recalibration built, final confirm pending. [Run record](runs/hamsterball/PROJECT_STATE.md) |
| 10 | TMNT 2: Battle Nexus (Windows, 2004) | 27,178 lifted functions, no `.reloc`, Direct3D 9 fixed function → GLES 3, CRI movies, real widescreen, four pads | **device-run**: build 3/4 on the S23, owner: "works really well", flicker gone; full-screen picture; build 3/4 frame rate not logged (build 1 log: 59.9–60 FPS steady at 1440×1080; build 2: 24.5–51.7 FPS at 2340×1080) ([download](https://github.com/MannyMor112/recomp-games/releases/download/tmnt2-build4/tmnt2-recomp-build4.apk)). [Run record](runs/tmnt2-battle-nexus/PROJECT_STATE.md) |
| 11 | Far Cry (Windows, 2004) | One exe and 25 engine DLLs, about 96,000 lifted functions, shader model 2 → GLES 3, the game's own shader compiler as a second program | **device-run** on the S23: 0.2 log 52–60 FPS at 2344×1080; 0.5 (larger menus, faster loading), owner: "The game works great", no log ([download](https://github.com/MannyMor112/recomp-games/releases/download/far-cry-v5/far-cry-5.apk), also in the store app; paid game, needs your own GOG copy). [Run record](runs/far-cry-1/PROJECT_STATE.md) |

Evidence: [`runs/`](runs/) and [`references/10-case-studies.md`](references/10-case-studies.md).

## Download the ported games

Playable ARM64 Android builds (Android 10+) are hosted on the separate
[**Recompiled Games**](https://mannymor112.github.io/recomp-games/) download page:

| Game | Build | Download | Notes |
|---|---|---|---|
| Serious Sam II (October 2005 Demo 2) | build 17 | [APK](https://github.com/MannyMor112/recomp-games/releases/download/games-v1/ss2-recomp-build17.apk) (43 MB); the app downloads the demo data on first start<br>Data files, if you want them separately: [`All_PC_Demo.gro`](https://github.com/MannyMor112/recomp-games/releases/download/games-v1/All_PC_Demo.gro) (338 MB), [`Content_PC_DEMO_FRA.gro`](https://github.com/MannyMor112/recomp-games/releases/download/games-v1/Content_PC_DEMO_FRA.gro) (18 MB), [`Content_DEU.gro`](https://github.com/MannyMor112/recomp-games/releases/download/games-v1/Content_DEU.gro) (206 KB), [`Content_ITL.gro`](https://github.com/MannyMor112/recomp-games/releases/download/games-v1/Content_ITL.gro) (195 KB) | build 16 **device-run** on a Galaxy S23; build 17 adds the automatic data download |
| Alien Arena 7.71.3 | build 6 | [APK](https://github.com/MannyMor112/recomp-games/releases/download/games-v1/alien-arena-recomp-build6.apk) (951 MB)<br>[source archive](https://github.com/MannyMor112/recomp-games/releases/download/games-v1/aa-source-build6.tar.gz) | **device-run** on a Galaxy S23; self-contained with the full data set |
| The Colonists 1.9.25 | build 8 | Not available: paid game | **device-run** on a Galaxy S23; unofficial fan port |
| Far Cry (2004) | app 0.5 | [APK](https://github.com/MannyMor112/recomp-games/releases/download/far-cry-v5/far-cry-5.apk) (34 MB); the app downloads 2.6 GB of game files after the player signs in to GOG<br>Also in the [store app](https://mannymor112.github.io/recomp-games/#store) | **device-run** on a Galaxy S23; paid game with your own GOG copy, no game data in the APK; unofficial fan port |
| Project Digimon Rumble Arena Remake v1.17 | build 6 | [APK](https://github.com/MannyMor112/recomp-games/releases/download/digimon-v1.17-build1/project-digimon-v1.17-android-build6.apk) (55 MB); the app downloads 3.2 GB of game data on first start | **device-run** on a Galaxy S23; fan-made game, unofficial build ([setup](https://mannymor112.github.io/recomp-games/#digimon-rumble-arena)) |
| TMNT 2: Battle Nexus (2004) | build 4 | [APK](https://github.com/MannyMor112/recomp-games/releases/download/tmnt2-build4/tmnt2-recomp-build4.apk) (13.4 MB); the app downloads 1.7 GB of game data on first start | **device-run** on a Galaxy S23; unofficial fan port, flicker gone, frame rate of build 3/4 not logged |

**The Colonists is a paid game**, so its Android build is not available for download.
See its [status and store links](https://mannymor112.github.io/recomp-games/#the-colonists); the [run record](runs/the-colonists/PROJECT_STATE.md) and the reusable code ([`kit/unity-mono/`](kit/unity-mono/README.md)) are here.

**Far Cry is a paid game too.** The app is free and in the store app; you need your own Far Cry copy on GOG. It signs in with the player's GOG account and downloads about 2.6 GB of game data on first start; the APK holds the game's program translated to ARM64, but no game data.
See its [status and download](https://mannymor112.github.io/recomp-games/#far-cry); the [run record](runs/far-cry-1/PROJECT_STATE.md) and the reusable code ([`kit/windows/d3d9-game/`](kit/windows/d3d9-game/README.md)) are here.

**TMNT 2: Battle Nexus** is published by Konami and belongs to its rights holders. This unofficial fan port publishes the Android build and game data for free on the owner's request. See its [status](https://mannymor112.github.io/recomp-games/#tmnt-2); the [run record](runs/tmnt2-battle-nexus/PROJECT_STATE.md) and the reusable code ([`kit/windows/d3d9-game/`](kit/windows/d3d9-game/README.md)) are here.

Install notes, controls and SHA-256 checksums are on the
[download page](https://mannymor112.github.io/recomp-games/); files live in the separate
[`recomp-games` releases](https://github.com/MannyMor112/recomp-games/releases),
not in this repository. Runs whose game data is not publicly redistributable stay local; see
[`runs/`](runs/).

## Quick start

`SKILL.md` carries standard skill frontmatter (`name: arm64-game-port`), so agents with skill
support load it automatically when you ask them to port, lift or recompile an x86-64 binary.

<details open>
<summary><b>Claude Code</b></summary>

Install it as a plugin from inside Claude Code (updates with `/plugin update`):
```
/plugin install arm64-game-port --marketplace MannyMor112/arm64-game-port
```
On Claude Code older than 2.1.275, run `/plugin marketplace add MannyMor112/arm64-game-port` first, then
`/plugin install arm64-game-port@arm64-game-port`.

Or clone it as a plain personal skill:
```bash
git clone https://github.com/MannyMor112/arm64-game-port.git \
  ~/.claude/skills/arm64-game-port
```
For a single project, clone into `.claude/skills/arm64-game-port` inside it instead.
</details>

<details>
<summary><b>OpenAI Codex</b></summary>

```bash
git clone https://github.com/MannyMor112/arm64-game-port.git \
  ~/.agents/skills/arm64-game-port
```
For a single repository, clone into `.agents/skills/arm64-game-port` at its root. Restart Codex
afterwards.
</details>

<details>
<summary><b>Gemini CLI</b></summary>

```bash
gemini skills install https://github.com/MannyMor112/arm64-game-port.git
```
Add `--scope workspace` for the current project only, then run `/skills reload`.
</details>

<details>
<summary><b>Cursor, Copilot, OpenCode, Cline and other agents (skills CLI)</b></summary>

The open [`skills`](https://skills.sh) CLI installs it into the agents you pick:
```bash
npx skills add MannyMor112/arm64-game-port
```
</details>

<details>
<summary><b>Any other agent</b></summary>

```bash
git clone https://github.com/MannyMor112/arm64-game-port.git
```
Then tell the agent:
> Read `arm64-game-port/SKILL.md` in full and follow it as your procedure. Start with Phase 0 and the references it
> lists. Keep `DEVLOG.md` and `PROJECT_STATE.md` as it describes.

VS Code with Copilot agent mode also reads skills from `.agents/skills/` and `.claude/skills/` in the workspace.
</details>

### Start a run

> Use the arm64-game-port skill to port the game in `./originals/` (my own legal copy) to ARM64
> Linux first, then to an Android APK. Set up the toolchain from `kit/toolchain`, copy `kit/` into this project, and
> follow the phases and gates in SKILL.md. Label every result, log evidence in DEVLOG.md, and stop at each gate to
> show me the result. When the run ends, write RETRO.md and prepare a pull request back to the skill repository.

**You need:** your own lawful copy of a glibc x86-64 Linux game (C or C++) or a 32-bit Windows game; a Linux host (native ARM64 is fastest,
x86-64 works through qemu-user) with tens of GB of free disk for large games; and, for Android, a device you can
install test builds on. The toolchain (LLVM 14, RetDec v5, qemu-user, Android NDK r27c) is set up by
[`kit/toolchain/`](kit/toolchain/TOOLCHAIN.md).

For a Windows game, start with the [Windows PE workflow](references/13-windows-pe.md). It covers
binary intake, ABI checks and startup diagnostics. Three PE32 games are device-run: Serious Sam II, Hamsterball and TMNT 2.
For a Direct3D 9 game start from [`kit/windows/d3d9-game/`](kit/windows/d3d9-game/README.md).

For a Unity game, `SKILL.md` first picks one of two paths: lift the engine of a Linux build ([16](references/16-unity-linux-lift.md)), or swap in
Unity's own Android player and convert the assets of a Windows build ([15](references/15-unity-games.md), [`kit/unity-swap/`](kit/unity-swap/README.md)).

## How it works

```mermaid
flowchart LR
    A[x86-64 ELF<br/>shipped binary] --> B[Stage A<br/>function map, jump tables, imports]
    B --> C[Decoder lift<br/>RetDec → LLVM IR, chunked]
    C --> D[Pass chain<br/>CF repair, jt, TLS, EH, x87]
    D --> E[AArch64 build<br/>+ runtime + interpreter]
    E --> F[ARM64 Linux]
    E --> G[Android APK]
    A -. qemu-user reference .-> H{{Differential gates}}
    F --> H
    G --> H
```

| Phase | Do | Gate |
|---|---|---|
| 0. Setup | Host inventory, binary with hashes, Stage A analysis, up-front decisions | Decisions written in PROJECT_STATE |
| 1. Pilot | Whole pipeline on a tiny binary with a perfect oracle | Byte-identical pilot output |
| 2. Lift | Decoder lift (chunked when big), pass chain, resolver, data image, TLS | Every chunk `llvm-as` clean; full coverage |
| 3. Build + runtime | Compile per chunk, link with a safe layout, runtime maps the image | 0 undefined; reaches lifted `main` |
| 4. Linux parity | Crash by crash, then the differential ladder | `-h` → debug logs → configs → savegames |
| 5. Android headless | NDK build, bionic shims, process model, emulated bionic rig, CI | Bionic parity in CI; device log |
| 6. Display + input | SDLActivity or frame sharing, GLES via EGL, touch layouts | Frames and usable input on device |
| 7. Perf + polish | Profile, remove redundant work, compare with emulation honestly | Measured numbers with method |

Full procedure and the 22 hard rules: [`SKILL.md`](SKILL.md).

### Verification labels

Claims made while using the skill always carry one of these labels, weakest to strongest. The word "works" is not
allowed.

`built` → `linked` → `executed (qemu-user)` → `functionally tested` → `device-run` → `benchmarked`

## Repository layout

| Path | Contents |
|---|---|
| [`SKILL.md`](SKILL.md) | Entry point for agents: rules, phases, gates, index |
| [`references/`](references/) | Setup, lifting passes, build/runtime, gates, debugging, bug classes, Android, threads/input, 3D, sessions and escalation |
| [`kit/`](kit/README.md) | Complete reference pipeline from the latest run: Stage A, lift driver, every IR pass, runtime, Android shell, toolchain |
| [`store/`](store/README.md) | Android game store for the finished ports: the app, the signed game list and the publishing tool (device-run with Alien Arena) |
| [`scripts/`](scripts/README.md) | Generic gate tools: 3D audit, JNI check, bionic closure, audio level, engine benchmark |
| [`templates/`](templates/) | `DEVLOG`, `PROJECT_STATE` and `RETRO` templates for a run |
| [`runs/`](runs/) | Project state and retrospective of every game ported so far |
| [`docs/`](docs/) | Source of the [project website](https://mannymor112.github.io/arm64-game-port/) |

## Contributing: send your run back

The skill improves only when runs feed it. **If you or your agent ran it on any binary, successful or not, please
open a pull request** with your `runs/<game>/` record and the lessons folded in: new bug classes, gates that let a
bug through, scripts you had to generalize. [CONTRIBUTING.md](CONTRIBUTING.md) lists exactly what to send, and
[IMPROVING.md](IMPROVING.md) explains the run → retro → fold-in loop. Bug reports, toolchain fixes, new hosts and a
Vulkan path are welcome too.

## Legal

**This repository contains no game files and never will:** no binaries, data, lifted IR, generated tables or APKs.
Use your own lawful copy of a game and respect its license when you distribute anything built from it. See
[NOTICE.md](NOTICE.md).

Everything written for this project is [MIT licensed](LICENSE). Third-party components keep their own licenses
([NOTICE.md](NOTICE.md)).
