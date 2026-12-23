# Notice: what is (and is not) in this repository

## No game content
This repository holds tools, runtime code and documentation only. It contains **no game binaries, game data,
lifted IR, generated tables derived from a game binary, or APKs**, and pull requests that add any will be refused.
To use the skill you need your own lawful copy of the game you port, and you must respect its license when you
distribute anything built from it. (The runs recorded here delivered APKs with non-free game data only privately.)

Where a lesson needs it, files quote a game's addresses, symbol names or very short strings, for example the
shader-rewrite table in `kit/src/gl_thunks.c` (short fragments of Alien Arena's GPL-2+ GLSL), for interoperability.
These are examples. Replace them for your game.

## Third-party components
| Component | Where | License |
|---|---|---|
| X11 protocol / Xlib headers (X.Org) | `kit/src/x11inc/X11/` | MIT/X11 (notices kept in each file) |
| RetDec (Avast) | linked by `kit/toolchain/mini_lifter.cpp`; fetched and built by `kit/toolchain/setup_toolchain.sh`, not included | MIT |
| gl4es (ptitSeb) | patched by `kit/scripts/build_gl4es.sh` / `gl4es_patch4.py`; source fetched separately (v1.1.6), not included | MIT |
| Game Porting Toolkit agent skills (Apple) | ideas adapted (not copied) in `references/12-sessions-and-escalation.md` and `references/11-3d-games.md` s9 | Apache-2.0 |
| SDL2, openal-soft, libjpeg-turbo, Khronos registry XML | built or downloaded by the kit scripts, not included | their own licenses |
| HLSLcc (Unity Technologies) | `kit/unity-swap/tools/hlslcc.patch` changes a few lines; source fetched by the build script, not included | MIT (parts under the notices in its `license.txt`) |
| Unity Android player, class library | needed by `kit/unity-swap/`, downloaded from Unity by the user, not included | Unity's terms |

Everything else is MIT (see LICENSE).
