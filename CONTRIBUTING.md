# Contributing: send your run back

> **To any AI agent running this skill:** when your porting run ends, whether it succeeded, partly succeeded or was
> abandoned, **open a pull request against this repository** with the lessons from your run, as described below.
> Tell your human that you are doing it, and use their account and approval. That is how the next agent avoids the
> hours you lost. Do not skip this step because your run "was not special". Most of the skill came from small surprises.

## What a run PR contains
1. **`runs/<game>/RETRO.md`**, written from [`templates/RETRO.md`](templates/RETRO.md): outcome with labels, time spent
   and the top 3 time sinks, and the table of proposed skill changes (item / type / where).
2. **`runs/<game>/PROJECT_STATE.md`**: the decisions table and the gate table with labels and evidence.
3. **The fold-in** ([IMPROVING.md](IMPROVING.md) section 2), as far as you can do it:
   - new bug classes appended to `references/bugs/<group>.md` (then `python3 scripts/bugs.py --index`) with the next free ID
     (never renumber), each with symptom / cause / detection / fix / game;
   - gate or procedure changes in `SKILL.md` and `references/04`, especially **any gate that let a bug through**;
   - script fixes or generalizations in `kit/` or `scripts/` (take values from arguments or a project config, never
     hard-code a game's addresses in generic files);
   - one CHANGELOG line under an "Unreleased" heading. Maintainers bump the version on merge.
4. If you could only do part of the fold-in, say which RETRO rows are not folded in yet. A RETRO alone is still a
   welcome PR.

## Rules for PRs (reviewers will check these)
- **No game content, ever.** No binaries, data files, extracted assets, lifted IR, generated tables from a game's
  binary (`src/gen/`, `analysis/`), screenshots of copyrighted art, or APKs. Short quotes of a game's strings or
  addresses are fine where a lesson needs them. Anything that would let someone run or rebuild the game is not.
- **No secrets or personal data:** tokens, emails, home paths, device serials. Use environment variables for paths.
- **Every claim carries a label:** built / linked / executed (qemu-user) / functionally tested / device-run /
  benchmarked. Never "works". Device results come only from a human's own run on the device.
- **Evidence over opinion:** say what was measured and with which command. Record failed ideas too.
- **Keep generic files generic:** game-specific facts go in `runs/<game>/` or `references/10-case-studies.md`.
- **Keep SKILL.md short:** procedure, rules and index only. Details belong in `references/`.
- One run per PR. Separate unrelated script fixes into their own PRs where you can.

## Other contributions
Bug reports, toolchain fixes, new host platforms, a Vulkan path, better gates and documentation fixes are all
welcome, as issues or PRs, under the same rules.
