# 09. Where the scripts are

| Need | Look at |
|---|---|
| Start, check or drive a port | `kit/scripts/port.py` (`init`, `doctor`, `analyze`, `plan`, `lift`, `status`); constants in `project.json`, read by `portconf.py` |
| Linux x86-64 pipeline and runtime, file by file | [kit/README.md](../kit/README.md) |
| Windows PE32 | [kit/windows/README.md](../kit/windows/README.md), references 13 and 14 |
| Unity: lifted Linux player / runtime swap | [kit/unity-mono](../kit/unity-mono/README.md) / [kit/unity-swap](../kit/unity-swap/README.md) |
| Google Play bundle | [kit/android-play](../kit/android-play/README.md) |
| Game-independent audits, gates, benchmark, delivery, bug-class lookup | [scripts/README.md](../scripts/README.md) |
| Test of the lift pipeline itself | [tests/README.md](../tests/README.md) |

Every script prints its usage or documents it in its header. A script named in a run record or a bug class but absent here is
from an earlier pipeline: [archive/openttd-pipeline.md](archive/openttd-pipeline.md) says what it did and what replaced it.
Common replacements:

| Old name | Now |
|---|---|
| `dup_defs.py` | `kit/scripts/check_dup_defs.py` |
| `lift_all.py`, `rebuild_all.sh` | `kit/scripts/lift_chunks.py` (or `port.py lift`) |
| `stage_a_analyze.py`, `analyze_elf.py`, `stage_a_df.py`, `stage_a_wz.py` | `kit/scripts/stage_a.py` |
| `inject_passes.py` | `kit/scripts/pass_ab.py` |
| `find_shadow_labels.py`, `apply_shadow_fix.sh` | `kit/scripts/fix_shadow_labels.py` |
| `fix_f80.py`, `fix_f80_i80.py` | `kit/scripts/fix_f80_double.py` |
| `fix_jmp.py`, `fix_jcc.py`, `fix_dropped_jcc.py` | `kit/scripts/pass_cfrepair.py` |
| `fix_pic_jumptables.py` | `kit/scripts/pass_jt.py` |
| `canon_intrinsics.py` | `kit/scripts/canon_asm.py` |
| `test_inapp_so.sh` | `kit/scripts/test_wz_so.sh` |
| `aaconf.py` | `project.json` + `kit/scripts/portconf.py` |
