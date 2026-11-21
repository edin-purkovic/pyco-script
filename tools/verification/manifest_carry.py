#!/usr/bin/env python3
# tools/verification/manifest_carry.py: a cut that changes only tools or docs carries its predecessor's results by the
# two manifests (CLAUDE.md, the amendment of 2026-11-20, evening; AQ344 (f)). The files the two manifests differ in,
# by content or by being in one alone, are each held to two things:
# - a glob of unread_paths.txt, the paths no build, suite or ctest entry reads (its lines, `#` a comment);
# - no CMake file or preset of the tree, and no source of the tests or the benchmarks, names it outside a comment, by
#   its path from the root or its file name, so a listed path that a build or a suite comes to read is refused here.
# A file of judging_paths.txt, a tool that gives or judges a verdict, is never carried here: a change to one can change
# what an earlier run's results say (AQ350; AQ347 was such a change), so the tool names each and exits 3, the auditor
# ruling the carry on the diff.
# Nothing is rebuilt to show it: a rebuild shows nothing about what ran (x102c: 2c's whole tar laid over x102b's tree
# gave all of its 50 files new times, and make, which compares times, ran the configure again and recompiled every
# object, 197 in debug, of unchanged sources).
# Usage: python3 -I tools/verification/manifest_carry.py <tree> <earlier manifest> <later manifest>
#          (exits 0 when the later cut carries the earlier's results, 1 naming each file that does not, 3 when only
#          judging tools stand between, each named, for the auditor's ruling on the diff)
#        python3 -I tools/verification/manifest_carry.py --self-test
import fnmatch, glob, json, os, re, shutil, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def manifest(path):
    entries = {}
    for line in open(path, encoding="utf-8"):
        parts = line.rstrip("\n").split("  ", 1)
        if len(parts) == 2 and re.fullmatch(r"[0-9a-f]{64}", parts[0]):
            entries[parts[1].removeprefix("./")] = parts[0]
    return entries


def unread_globs(path):
    return [line.strip() for line in open(path, encoding="utf-8") if line.strip() and not line.startswith("#")]


# Whether a path is a judging tool's: a glob of judging_paths.txt holds it and no `!` line takes it back out.
def judging(path, globs):
    held = False
    for pattern in globs:
        if pattern.startswith("!"):
            held = held and not fnmatch.fnmatch(path, pattern[1:])
        elif fnmatch.fnmatch(path, pattern):
            held = True
    return held


# The tree's files that a build or a suite is made from: its CMake files and presets, and the sources of the tests and
# the benchmarks, whose run-time reads name what they read.
def readers(tree):
    paths = [os.path.join(tree, "CMakeLists.txt"), os.path.join(tree, "CMakePresets.json")]
    for pattern in ("cmake/*.cmake", "pyco-script/**/CMakeLists.txt", "tests/**/CMakeLists.txt", "benchmarks/**/CMakeLists.txt", "tests/**/*.cpp", "tests/**/*.h", "tests/**/*.inc",
                    "benchmarks/**/*.cpp", "benchmarks/**/*.h"):
        paths += glob.glob(os.path.join(tree, pattern), recursive=True)
    return sorted(set(path for path in paths if os.path.isfile(path)))


# A reader's text with what reads nothing taken out: a CMake file's `#` comments and a cache variable's description
# (`CACHE <type> "..."`), the presets' names and descriptions, and C++'s `//` comments, so a file named only there is
# not read.
def uncommented(path):
    text = open(path, encoding="utf-8", errors="replace").read()
    if path.endswith((".cmake", "CMakeLists.txt")):
        text = "\n".join(line.split("#", 1)[0] for line in text.split("\n"))
        return re.sub(r'CACHE\s+[A-Z]+\s+"[^"]*"', "", text)
    if path.endswith(".json"):
        def plain(value):
            if isinstance(value, dict):
                return {key: plain(each) for key, each in value.items() if key not in ("displayName", "description")}
            return [plain(each) for each in value] if isinstance(value, list) else value
        return json.dumps(plain(json.loads(text)))
    return re.sub(r"//[^\n]*", "", text)


def carry(tree, earlier, later, globs, judges=()):
    before, after = manifest(earlier), manifest(later)
    differing = sorted(path for path in set(before) | set(after) if before.get(path) != after.get(path))
    texts = {path: uncommented(path) for path in readers(tree)}
    refused, judged = [], []
    for path in differing:
        if judging(path, judges):
            judged.append(path)
            continue
        listed = [pattern for pattern in globs if fnmatch.fnmatch(path, pattern)]
        named = [os.path.relpath(reader, tree) for reader, text in texts.items() if path in text or re.search(r"(?<![A-Za-z0-9_.-])" + re.escape(os.path.basename(path)) + r"(?![A-Za-z0-9_])", text)]
        if not listed:
            refused.append(f"{path}: not among the paths no build or suite reads")
        elif named:
            refused.append(f"{path}: listed ({listed[0]}), but named by {', '.join(named[:3])}")
    return differing, refused, judged


def self_test():
    failures = []
    root = tempfile.mkdtemp(prefix="manifest_carry_")
    try:
        os.makedirs(os.path.join(root, "tools/verification"))
        os.makedirs(os.path.join(root, "docs/claude"))
        open(os.path.join(root, "CMakeLists.txt"), "w").write('# the gate, gate.py, is named only here in a comment\nadd_test(NAME x COMMAND python3 tools/verification/check.py)\n')
        globs = ["docs/claude/*", "tools/verification/*.py"]

        def manifests(changed):
            files = ["docs/claude/notes.md", "tools/verification/gate.py", "tools/verification/check.py", "pyco-script/src/a.cpp"]
            with open(os.path.join(root, "before.sha256"), "w") as out:
                out.write("".join(f"{'0' * 64}  {name}\n" for name in files))
            with open(os.path.join(root, "after.sha256"), "w") as out:
                out.write("".join(f"{('1' if name in changed else '0') * 64}  {name}\n" for name in files))
            return os.path.join(root, "before.sha256"), os.path.join(root, "after.sha256")

        judges = ["tools/verification/*", "!tools/verification/gate.py"]
        _, refused, judged = carry(root, *manifests(["docs/claude/notes.md", "tools/verification/gate.py"]), globs, judges)
        if refused or judged:
            failures.append(f"a doc and the gate, which no build reads and which judges nothing, must carry: {refused}, {judged}")
        _, refused, judged = carry(root, *manifests(["tools/verification/check.py"]), globs)
        if not refused or "named by CMakeLists.txt" not in refused[0]:
            failures.append(f"a listed tool a ctest entry runs must be refused: {refused}")
        _, refused, judged = carry(root, *manifests(["pyco-script/src/a.cpp"]), globs)
        if not refused or "not among" not in refused[0]:
            failures.append(f"a source must be refused: {refused}")
        # AQ350: a judging tool no build reads (here gate.py's neighbour, which no CMake file names) is held apart.
        _, refused, judged = carry(root, *manifests(["tools/verification/gate.py", "docs/claude/notes.md"]), globs, ["tools/verification/*"])
        if refused or judged != ["tools/verification/gate.py"]:
            failures.append(f"a changed judging tool must be held apart for the auditor, never carried: {refused}, {judged}")
    finally:
        shutil.rmtree(root, ignore_errors=True)
    for failure in failures:
        print(f"manifest_carry self-test: FAILED: {failure}")
    print("manifest_carry self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 1 if failures else 0


if __name__ == "__main__":
    if sys.argv[1:] == ["--self-test"]:
        sys.exit(self_test())
    if len(sys.argv) != 4:
        print("usage: manifest_carry.py <tree> <earlier manifest> <later manifest> | --self-test")
        sys.exit(2)
    tree = os.path.abspath(sys.argv[1])
    differing, refused, judged = carry(tree, sys.argv[2], sys.argv[3], unread_globs(os.path.join(HERE, "unread_paths.txt")),
                                       unread_globs(os.path.join(HERE, "judging_paths.txt")))
    print(f"manifest_carry: the manifests differ in {len(differing)} files: {', '.join(differing) or 'none'}")
    for line in refused:
        print(f"manifest_carry: REFUSED: {line}")
    for path in judged:
        print(f"manifest_carry: JUDGING TOOL: {path}: it gives or judges a verdict, so the auditor rules the carry on the diff")
    if refused:
        print(f"manifest_carry: no carry: {len(refused)} file(s) a build or a suite may read")
    elif judged:
        print(f"manifest_carry: not carried by the tool: {len(judged)} judging tool(s) changed; the auditor rules the carry on the diff")
    else:
        print("manifest_carry: the later cut carries the earlier's results")
    sys.exit(1 if refused else 3 if judged else 0)
