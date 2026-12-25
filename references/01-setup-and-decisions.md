# 01. Setup, target choice and the decisions to make first

## 1. Host inventory (write it into the DEVLOG before anything else)
Record: OS, CPU count, RAM and swap, free disk, GPU, compilers (gcc/clang versions), binutils, python, java,
docker, Android SDK/NDK, qemu, KVM availability, network access, per-command time limits of the agent harness.

Why it matters (OpenTTD run): 2 vCPU, 1.9 GB RAM, no swap, 20-28 GB disk, a 120 s cap per tool call, and background
processes killed when a tool call returned. These limits drove most tool choices:
- remill/McSema could not be built (LLVM-scale C++ build exceeds RAM) -> RetDec v5.0 prebuilt.
- Whole-binary RetDec runs were infeasible (~17 h) -> chunked raw-mode lifting.
- Giant functions needed `llvm-split` and sequential `-O0` compiles; parallel clang on big modules thrashed RAM.
- Disk filled up repeatedly (lifted IR reached 4 GB): delete regenerable intermediates, keep compressed snapshots.
- Long jobs must run in foreground slices that fit the tool cap and be **resumable** (skip existing outputs).

Install early (all worked): `qemu-x86_64-static` and `qemu-aarch64-static` (multiarch v7.2.0-1), an aarch64 glibc
sysroot/toolchain (bootlin `aarch64--glibc--stable-2024.05-1`), clang/LLVM 14 (the lifted IR is LLVM-14 typed-pointer
IR; newer clang cannot parse it), python `capstone`, `pyelftools`, `lief`, `unicorn`.

## 2. Emulator / test strategy decision
Options considered: ARM64 Android emulator (needs SDK + KVM), qemu-system ARM64 VM (TCG only, heavy), x86-64 Android
emulator. Chosen: **qemu-user** for ELF-level differential testing, and later a **qemu-user + real bionic root**
rig (see 07). Device testing is done by the human on the phone. Record the decision and its consequence
("APK-level compatibility cannot be claimed from this host").

## 3. Target acquisition (provenance is part of the deliverable)
- Download from the official source over HTTPS; record URL, tarball SHA-256 and binary SHA-256.
- Free asset set if the game needs one (OpenTTD: OpenGFX 7.1, plus the bundled NoSound/NoMusic sets).
- Keep the original tarball in the repo (or a manifest of it) so CI can rebuild assets and run the native reference.
- License: OpenTTD is GPLv2; keep license text and a source offer with anything packaged.

## 4. Stage A analysis (machine-readable, `port.py analyze` -> `kit/scripts/stage_a.py`)
Record at least: ELF type (ET_EXEC non-PIE is easiest: fixed addresses), entry, interpreter, sections and sizes,
NEEDED libs, imported functions/objects, relocation counts by type, PLT range, init_array size, TLS segment,
whether symbols exist (`.dynsym` names are a permanent localization accelerator: `nm -D` on the original),
function map from `.eh_frame` FDEs, indirect call/jump census.

Scale: above ~1 M instructions the analysis must stream (lite sweep into compact arrays; full capstone detail only on
demand for indirect sites, jump-table windows, `lea rip`). Keeping 6.59 M detailed instructions ran 32 h at 5 GB RSS
(T12); the streaming version took 2.4 min. Also count: mid-function jumps (cold fragments, L26), `lock` instructions,
x87 instructions, LSDA/catch sites, TLS relocs, GLIBCXX level.

Feasibility signals:
- Statically linked big libraries (OpenTTD: SDL2, OpenSSL, ICU, liblzma, curl, fmt) are lifted code, not imports.
  That is good for portability (no foreign .so needed) but means SDL video backends are whatever the binary
  contains (x11/wayland/offscreen/dummy for OpenTTD).
- Imports of the C++ runtime (`std::__cxx11::*`, `std::thread`, locale) mean the target needs a **glibc-ABI
  libstdc++** (on Android you must build one; see 07).
- C++ exceptions and threads are the two big semantic risks; note how many functions have LSDA/catch tables and how
  many `std::thread` starts exist.

## 5. Pilot first (do not skip)
Run the complete pipeline on a small binary with a perfect oracle before the real game. OpenTTD's pilot was dfrotz
(Z-machine interpreter, libc-only) with scripted Zork input: transcripts and save files compared byte-for-byte.
The pilot found the lifter's systemic families (see 06, families A-F) cheaply. Choose a pilot that uses the same
compiler family and some of the same idioms (jump tables, SSE, stdio).

Lesson from the pilot: the distro build's jump tables defeated RetDec's structured output; the pilot was rebuilt
without jump tables. For the real game the answer was decoder-level lifting plus explicit jump-table passes, not
rebuilding.

## 6. Decisions to make BEFORE lifting (write them in PROJECT_STATE.md)
| Decision | OpenTTD choice | Recommendation for the next game |
|---|---|---|
| Lifter | RetDec v5 raw mode, then decoder-only relift via `src/mini_lifter.cpp` | Start at decoder level; RetDec's optimized output drops all indirect calls/jumps |
| Register file | process-global LLVM globals (`@rax`, `@rsp`, flags, xmm, st0-7) | Decide now: `__thread` register file if the game needs threads; global is simpler and faster |
| Stack model | emulated x86 stack ("estack"); caller pushes return VMA, callee pops at `ret` | Same; write the balance checker early |
| Address layout | x86 image mapped at its original VMAs (0x400000..0x3f0e168); ARM code linked at 0x40000000 | Same for ET_EXEC; reserve the window before anything else maps there |
| Unknown indirect targets | resolver table + x86 interpreter fallback | Same (required) |
| C++ runtime | glibc-ABI libstdc++ (buildroot on Linux; GCC 13.2 libstdc++-v3 built for bionic on Android) | **Lift the x86 libstdc++ + libgcc_s as images** (DF, rule 11); native libstdc++ only if the game imports very little C++ |
| Threads | worker bodies skipped; save thread inline; `-v sdl:no_threads` | See 08; decide per game |
| Exceptions | catch by lifted code aborts loudly (designed fix not built) | Count catch sites in Stage A; budget the wrapper design if needed |
| Android process model | game runs as a fresh exec'd PIE from `nativeLibraryDir` | ET_EXEC at low VMAs (OpenTTD, DF): exec'd process; PIE rebased high (Doom): in-app `.so` (SKILL rule 8) |
| Lift granularity | one run | Chunks above ~1 M insns (02 s3c); pilot 2,000 functions first |
| Delivery channel | CI-built APK as a GitHub release asset | Same for free/open games. Proprietary game data (DF): private release unless the owner asks for a public one; then a public release asset with `auth none`, rights-holder credit and takedown. GitHub release assets are capped at 2 GiB (T38) |

## 7. Resource and process rules
- Keep a gitignored build dir for multi-GB IR; commit the **final** IR compressed (`ir/*.ll.xz`, ~385 MB repo) so CI
  can rebuild without the lifter.
- Every long step resumable; every script prints counts (sites found / fixed / skipped).
- Time-box investigations; when a device-only bug has no log, the first fix is better logging (see 08).
- A lost scheduled wake cost three hours once: re-arm wakes after every step that waits on CI.
