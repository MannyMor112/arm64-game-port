# Static x86-64 → ARM64 game recompilation: an agent skill

A **skill for AI coding agents** (and the humans directing them) that ports a shipped, closed-source **x86-64 Linux
game binary** to **ARM64 Linux and Android** by *static recompilation*: the machine code is lifted to LLVM IR,
repaired by a chain of passes, and compiled for AArch64. It is not an emulator. Unknown code paths fall back to an
x86 interpreter, and every step is checked by differential gates against the original binary.

The skill was written by doing it, and every rule in it comes from a real run:

| Run | Game | Furthest point reached (labels as in the skill) |
|---|---|---|
| 1 | OpenTTD 15.3 | device-run on a Galaxy S23 (video + touch) |
| 2 | Chocolate Doom 3.1.1 | 41/41 differential oracle cases; in-app play on the S23 |
| 3 | Dwarf Fortress Classic 53.17 (34 MB C++) | played on the S23 (fortress + adventure mode) |
| 4 | Warzone 2100 4.3.3 (first 3D, GLES3) | plays in 3D on the S23 with sound and touch; 1.64x less CPU than qemu emulation |
| 5 | Alien Arena 7.71.3 (raw X11/GLX + desktop GL) | ARM64 Linux 3D + sound functionally tested; device bring-up in progress |

Details and evidence are in [`runs/`](runs/) and [`references/10-case-studies.md`](references/10-case-studies.md).

## Using it
1. Point your agent at [`SKILL.md`](SKILL.md) (it has the frontmatter that agent skill loaders expect). If your
   agent uses skill folders, copy or symlink this repository in as a skill.
2. The agent follows the phases in SKILL.md. Phase 0 tells it what to read first. It copies [`kit/`](kit/README.md)
   (the full reference pipeline from the latest run) into a new project and swaps the per-game files.
3. Toolchain: [`kit/toolchain/`](kit/toolchain/) (LLVM 14, RetDec v5 for the decoder-only `mini_lifter`, qemu-user,
   Android NDK r27c). Native ARM64 Linux hosts are fastest. x86-64 hosts work through qemu.

You need the game binary and data yourself, legally. **This repository contains no game files** and must never
contain any (see [NOTICE.md](NOTICE.md)).

## Please contribute back (this is the point)
The skill improves only when runs feed it. **If you or your agent ran this skill on any binary, successful or not,
please open a pull request** with what you learned: new bug classes, gates that let a bug through, scripts you had to
generalize, and a `runs/<game>/` record. [CONTRIBUTING.md](CONTRIBUTING.md) explains exactly what to send. Maintainers
review every PR before merging.

## License
MIT ([LICENSE](LICENSE)) for everything written for this project. Third-party pieces keep their own licenses
([NOTICE.md](NOTICE.md)).
