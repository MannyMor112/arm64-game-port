#!/usr/bin/env python3
"""Consistency check of the skill's text and scripts (no toolchain needed):
relative links resolve; the procedure names no script that is missing; Python and shell files parse; the bug-class index is current;
copies that must stay identical are; SKILL.md stays short; versions agree. Usage: check_repo.py"""
import ast, os, re, subprocess, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); os.chdir(ROOT)
files = subprocess.run(["git", "ls-files", "-co", "--exclude-standard"], stdout=subprocess.PIPE, text=True, check=True).stdout.split("\n")
files = [f for f in files if f and os.path.exists(f)]
read = lambda f: open(f, encoding="utf-8", errors="replace").read()
errors = []
SKILL_WORDS = 3000
TWINS = [("scripts/" + n, "kit/android/" + n) for n in ("check_so_symbols.py", "check_bionic_closure.py", "check_jni.py")]
# These describe past runs, or map old names to new ones: they may name scripts that no longer exist.
HISTORY = ("runs/", "references/archive/", "references/bugs/", "references/09-", "references/10-", "CHANGELOG.md")
# Scripts of the private experiment repository that the procedure still mentions as such.
KNOWN = set(read("tests/external_scripts.txt").split())

base = {os.path.basename(f) for f in files}
for f in files:
    if f.endswith(".md"):
        text = read(f)
        for link in re.findall(r"\]\(([^)\s]+)\)", re.sub(r"`[^`]*`", "", text)):
            p = link.split("#")[0]
            if p and not re.match(r"[a-z]+:", p) and not os.path.exists(os.path.join(os.path.dirname(f), p)):
                errors.append(f"{f}: broken link {link}")
        if f == "SKILL.md" or f.startswith(("references/", "kit/", "scripts/", "templates/", "tests/")) and not f.startswith(HISTORY):
            for n in sorted(set(re.findall(r"[\w-]+\.(?:py|sh)\b", text)) - base - KNOWN):
                errors.append(f"{f}: names {n}, which is not in the repository")
    elif f.endswith(".py"):
        try:
            ast.parse(read(f))
        except SyntaxError as e:
            errors.append(f"{f}: {e}")
    elif f.endswith(".sh"):
        r = subprocess.run(["bash", "-n", f], stderr=subprocess.PIPE, text=True)
        if r.returncode:
            errors.append(f"{f}: {r.stderr.strip()}")
for n in KNOWN & base:
    errors.append(f"tests/external_scripts.txt: {n} exists now, remove it from the list")
for a, b in TWINS:
    if read(a) != read(b):
        errors.append(f"{a} and {b} differ")
words = len(read("SKILL.md").split())
if words > SKILL_WORDS:
    errors.append(f"SKILL.md has {words} words (limit {SKILL_WORDS}): move details to references/")
v = {f: re.search(p, read(f)) for f, p in (("SKILL.md", r"skill v([\d.]+\d)"), ("README.md", r"skill-v([\d.]+\d)"),
                                           ("CHANGELOG.md", r"(?m)^## ([\d.]+\d) "), ("docs/index.html", r"Agent skill · v([\d.]+\d)"))}
if len({m and m.group(1) for m in v.values()}) != 1:
    errors.append("versions differ: " + ", ".join(f"{f} {m and m.group(1)}" for f, m in v.items()))
if subprocess.run([sys.executable, "scripts/bugs.py", "--index", "--check"]).returncode:
    errors.append("references/06-bug-classes.md is stale")
print("\n".join(errors) or f"OK: {len(files)} files, SKILL.md {words} words")
sys.exit(bool(errors))
