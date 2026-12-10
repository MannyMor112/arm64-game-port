# PROJECT_STATE: <game> <version> -> <target device>

Skill version used: <e.g. 0.2>. Updated: <date>.

## Target
- Source URL, tarball SHA-256, binary SHA-256:
- ELF type / PIE / stripped / entry / .text size:
- NEEDED libs; statically linked libraries:
- Imports (count), callback-taking imports (list), C++ runtime imports (yes/no):
- Threads used for: <list>; exceptions caught in: <count of catch sites>

## Decisions (01, section 6)
| Decision | Choice | Why |
|---|---|---|
| Lifter | | |
| Register file (global / __thread) | | |
| Address layout (image window, ARM text base) | | |
| Unknown targets (resolver + interpreter) | | |
| C++ runtime on target | | |
| Threads | | |
| Exceptions | | |
| Target process model | | |
| Delivery channel | | |

## Gate status (04)
| Gate | Status | Label | Evidence (DEVLOG entry / run id) |
|---|---|---|---|
| G0 IR valid | | | |
| G1 Link clean + dup_defs | | | |
| G2 Reaches lifted main | | | |
| G3 Help text identical | | | |
| G4 Debug-log differential | | | |
| G5 Output files | | | |
| G6 Savegame parity (ticks: ...) | | | |
| G7 Target headless (emulated) | | | |
| G8 Device headless | | | |
| G9 Device interactive | | | |
| G10 Benchmark | | | |

## Deliberate deviations
- <what, why, how verified, how to remove>

## Open items
- <item, class ID, next step>
