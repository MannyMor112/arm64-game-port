# Instructions for AI agents

This repository **is** an agent skill. What you should do depends on why you are here.

## You were asked to port, lift or recompile an x86-64 binary
Read [`SKILL.md`](SKILL.md) in full and follow it as your procedure, starting with Phase 0. Do the porting work in a
**separate project directory**, never inside this repository: copy [`kit/`](kit/README.md) into that project and keep
your `DEVLOG.md`, `PROJECT_STATE.md` and `RETRO.md` there ([`templates/`](templates/)).

The owner's ports live in their private experiment repository, one folder `projects/<game>/` each: project sources, notes, build scripts
and APK releases. This repository holds only the skill: procedure, helper scripts, bug classes and the text records in `runs/`.

## You finished (or abandoned) a run
Follow [`CONTRIBUTING.md`](CONTRIBUTING.md) and, with your human's approval and account, open a pull request here
with `runs/<game>/` and the lessons folded in. Failed runs count.

## You were asked to edit this repository
- Keep `SKILL.md` short: procedure, rules and index. Details go in `references/`.
- Bug classes live in `references/bugs/<group>.md`, append-only: next free ID from `python3 scripts/bugs.py --next L`, never renumber.
  `references/06-bug-classes.md` is generated: run `python3 scripts/bugs.py --index`.
- Before you push: `python3 tests/check_repo.py`, and `python3 tests/run_e2e.py` for any change in `kit/scripts/`.
- Game-specific facts go in `runs/<game>/` or `references/10-case-studies.md`, not in generic files.
- Every claim carries a label: built / linked / executed (qemu-user) / functionally tested / device-run /
  benchmarked. Never "works".
- Never commit game binaries, data, lifted IR, generated tables, APKs, secrets, emails or home paths.
- Add a line under an "Unreleased" heading in `CHANGELOG.md`.
- The website lives in `docs/index.html` (static, no build step). Update its numbers when the results table in
  `README.md` changes.
