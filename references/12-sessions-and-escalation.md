# 12. Sessions, handoffs and escalation (working discipline across context resets)

**Provenance:** adapted from the workflow skills in Apple's Game Porting Toolkit
(`apple/game-porting-toolkit`, `game-porting-skills/skills/porting-methodology`, `porting-validate`,
`porting-handoff`; Apache-2.0), rewritten for static recompilation. Apple's material targets Metal ports with source
code. What is kept here is the part that does not depend on Metal. **Status: not yet used in a run.** The problems
it targets already appear in this skill's records (T7 stale facts, T11 unrecorded results, T16 hand patch outside the
chain, T21 rabbit hole, A31 "two theories before asking the owner"). Fold the first run that uses it back in (IMPROVING.md).

A port with this skill takes days and many agent sessions. The phases and gates in SKILL.md say *what* to prove.
This file says how to keep the work coherent when the context resets between sessions.

## 1. Session start protocol (every session, before any other work)
1. Read `PROJECT_STATE.md` in full, especially **Watch list** and **Last handoff** (templates/PROJECT_STATE.md).
2. Read the last 5 `DEVLOG.md` entries. Their `Next:` lines are the plan, unless the owner says otherwise.
3. Re-derive any address, symbol or count you are about to rely on (T7). A handoff gives you a lead, not evidence.
4. Load the references for the current phase (SKILL.md phase table), and 05 s3 (symptom table) if a bug is open.
5. Tell the owner in 2-3 lines where the run stands and what this session will try to reach (one gate or one bug).

If `PROJECT_STATE.md` does not exist, the run has not done Phase 0: start there.

## 2. Scope of a session
- **One gate or one bug class per session.** If it does not fit, split it and write the split into PROJECT_STATE.
- Before you start work, write the session's success check as a gate line (e.g. "G4: 52/52 DataHash lines equal").
- At every stable point (gate green, class fixed and swept) say it is a good time to commit, and say which files.
  Never use `git checkout --`, `git reset --hard` or `git clean` on paths with uncommitted work. Build outputs are
  gitignored, so a checkout does not restore them (T3); snapshot them first (rule 3).
- Stop stale processes **by PID** before each run (T14), and check that the product contains the change (T17, T18).

## 3. Marking temporary code so it can be found
Every shortcut in the runtime, shims, Android shell or kit scripts carries a greppable marker:
```c
// STUB(G9): fake audio device, returns silence -> replace with the OpenSL backend (A26)
// HARDCODED(G6): image base 0x2000000000 -> read from the project config (IMPROVING 6)
```
The tag names the gate that must remove it. `grep -rn 'STUB(G9)\|HARDCODED(G9)'` is then the exact task list for that
gate, and the PROJECT_STATE "Deliberate deviations" table carries the totals. A gate that is meant to be final
(G6, G9, G10) is not green while markers tagged with it remain, unless the owner accepts each one in writing.
Never mark lifted IR this way: IR fixes go into a scripted pass (rule 2, T16).

## 4. Hypothesis budget and escalation
Count only hypothesis-driven attempts: you have a theory, you make a change or measurement that tests it, and the
result rules it out. Compile fixes and typos do not count.

- Say each attempt in the DEVLOG or chat as **"Attempt N/5 on <symptom>: hypothesis <X>; test <Y>"**, and record the
  ruled-out theory (05 s4). A new theory about the same symptom is still the same issue.
- **Before attempt 1:** check the symptom table in 05 s3 and `scripts/bugs.py -s WORD`, and for 3D 11 s9. The class may already be known.
- **After 5 ruled-out hypotheses on one symptom: stop and bring it to the owner.** Include what you saw, what each
  test ruled out, the logs/frames you have, and one concrete question (e.g. "what did you see on screen just before the
  freeze?", "can you record the screen while you press fire?"). Device symptoms are often explained by something only
  the owner can see (A31: camera moved, not a renderer bug).
- **Stop at once, before 5, when** you are trying permutations with no theory, you have added and removed the same
  log line twice, you are reading the same file a third time for something it does not contain, or a side tool is
  eating the session (T21: time-box it, then drop it).
- **After asking the owner a question, wait for the answer.** Do not keep working on a guess in the meantime.
- **Ask, do not guess, when the codebase cannot tell you something**: device behaviour, what the owner saw, which mode
  they played, phone settings (T23 power saving), data they own. Do not ask what a reference here already answers.

## 5. Self-review before calling a gate green (in addition to the gate itself, 04)
Do this in a **fresh session** when possible, so you do not review your own work with the assumptions that made it.
1. **It ran.** The gate's command ran on the product built from this commit, and the output is in the DEVLOG. A code
   reading is not a gate.
2. **Lower gates.** G3 at least, re-run after the last fix (05 s4).
3. **Trace the data.** For every new shim field, env switch or config value: grep every reader and check it consumes
   what was written, and every value read was written somewhere (rule 17 "read the consumer", R22 env leak).
4. **Rewrites lost nothing.** For any file rewritten in full, diff it against the last commit. Look for dropped cases,
   truncated tables and "omitted for brevity" placeholders.
5. **No silent defaults.** Look for `default:` branches or fallbacks that turn an unknown value into a plausible one
   (an unknown GL enum mapped to `GL_RGBA`, an unknown import auto-stubbed to return 0). Make them log loudly (rule 5).
6. **Leftovers.** Remove temporary logging and forced env values, or turn them into documented `RECOMP_*` switches
   (05 s2). Count the remaining `STUB(`/`HARDCODED(` markers.
7. **Ask for review.** Send the owner the gate evidence and the list of open markers before you write the handoff.

## 6. Handoff (end of every session, including when you abandon one)
1. Ask the owner to commit, or commit if they told you to.
2. Update the **Watch list** in PROJECT_STATE: add unresolved risks and traps, remove resolved ones, one line each.
   Keep PROJECT_STATE under ~200 lines. Move history to the DEVLOG, not into the watch list.
3. Replace **Last handoff** in PROJECT_STATE:
   - what was done (one paragraph, with labels);
   - evidence compared (which oracle/frames/logs, what matched, what diverged and whether that is expected);
   - deferred work as grep patterns (`grep -rn 'STUB(G9)'`);
   - known issues with class IDs;
   - decisions made this session and why, so the next session does not undo them;
   - references to load next, and the single next step.
4. Tell the owner the next step. Recommend starting a fresh session for it.

The handoff is also a checkpoint for the owner: they can correct it before the next session reads it.
