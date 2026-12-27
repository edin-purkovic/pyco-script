#!/usr/bin/env python3
# added_case.py: whether a reversion row's catch stands once its own suite's test sources have changed (007/01, the
# implementor's proposal of 2026-12-26). A case added to a suite changes the suite's binary, so by the code rule
# (carry.py) every row of the suite runs again, though the case that caught a row is what it was: 006/05-3's last
# table ran 300 semantic rows again for the cases its stages added.
#
# A run of a row caught by a case keeps two things in its entry (`made`): the digest of what each case that caught it is
# made of, and one of everything the suite's own objects are built from outside the suite's folder. The row then
# carries, unbuilt, over a change of the folder alone, when all of these hold, and runs otherwise:
# - **Its binary is the same but for the suite's own objects** (build_skip.py's proof, without a build), an object being
#   the suite's own when it reads a file of `tests/<suite>/`; and those are built by the same commands from the same
#   files outside the folder (`apart`), the library's headers among them.
# - **A case that caught it is the same** (`cases_of`): its function, every function and value of the folder it reaches by
#   name, and what stands in those files beside functions and values, a comment aside. Only two lines are read past: a
#   case's line in run_tests.cpp's list and its declaration in a header. So what is added changes no older case unless
#   the older one can reach it.
# - **Its run caught it by a FAIL line, in a pass.** A row not caught, one caught by a stop alone, whose case its result
#   doesn't name, one by load marks alone, a column's run, and a row whose edit is in the folder run again.
# - **It is not its suite's sample:** one row of each suite and kind, drawn with the table's seed from those that would
#   carry, runs again. One that a case of `same` no longer catches reruns every row of its suite this rule carried.
# Every case of a suite runs with the table's one seed, and none is told its place in the list (test.cpp), so a case
# added before another changes nothing it is given. The generator's suite is never carried by this rule: its cases draw
# their programs from the whole folder.
# Usage: python3 -I added_case.py <old tree> <new tree>   each suite's cases that differ, one line a suite
#        python3 -I added_case.py self-test
import hashlib
import os
import re
import shutil
import sys
import tempfile

sys.dont_write_bytecode = True  # no __pycache__ in the tree
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import carry  # noqa: E402
import recorded_only  # noqa: E402

LISTED = re.compile(r'^\s*\{"(\w+)", (\w+)\},\n', re.M)
DECLARED = re.compile(r"^void \w+\((?:pyco_script::)?test::context_t \*context\);\n", re.M)
A_DECLARATION = re.compile(r"^[ \t]*[A-Za-z_][\w:<>*& \t]*\([^;{}=]*\);[ \t]*$", re.M)
COMMENT = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|//[^\n]*|/\*.*?\*/', re.S)
WORD = re.compile(r"\b[A-Za-z_]\w*\b")
WITHOUT = ("generator", "test")


def _bare(text):
    """The text with no comment, a string that holds `//` kept."""
    return COMMENT.sub(lambda found: found[0] if found[0][0] in "\"'" else "", text)


def _pieces(text):
    """A file's functions and values, {name: [its text]}, and the rest of the file."""
    pieces, rest, at = {}, [], 0
    found = sorted((match.span(), match[2]) for pattern in (recorded_only.FUNCTION, recorded_only.VALUE) for match in pattern.finditer(text))
    for (begin, end), name in found:
        if begin < at:
            continue  # inside the one before it
        rest.append(text[at:begin])
        pieces.setdefault(name, []).append(text[begin:end])
        at = end
    rest = "".join(rest + [text[at:]])
    # A blank line stands between two pieces, and in no code but a raw string's.
    return pieces, rest if 'R"' in rest else "\n".join(line for line in rest.split("\n") if line.strip())


def cases_of(tree, suite):
    """{case: the digest of what it is made of}, by the suite's sources (the head of this file)."""
    folder = os.path.join(tree, "tests", suite)
    files = {}
    for name in sorted(os.listdir(folder)):
        if name.endswith((".cpp", ".h", ".inc")):
            with open(os.path.join(folder, name), encoding="utf-8") as file:
                files[name] = file.read()
    listed = LISTED.findall(files.get("run_tests.cpp", ""))
    if "run_tests.cpp" in files:
        files["run_tests.cpp"] = LISTED.sub("", files["run_tests.cpp"])
    held = {name: _pieces(_bare(DECLARED.sub("", text) if name.endswith(".h") else text)) for name, text in files.items()}
    # What a file's rest names is reached with the file, a function's declaration aside, which calls nothing; a rest that
    # joins names (`##`) may name anything in its file. A header is in every file, and the runner's main runs every case,
    # so both are part of each.
    common = [name for name in held if name.endswith((".h", ".inc"))] + (["run_tests.cpp"] if "run_tests.cpp" in held else [])
    named = {name: set(held[name][0]) if "##" in rest else set(WORD.findall(A_DECLARATION.sub("", rest))) for name, (_, rest) in held.items()}
    shared = {}  # a name another file can call: {name: [file]}
    for name, (pieces, _) in held.items():
        for word, texts in pieces.items():
            if any(not text.lstrip().startswith("static ") for text in texts):
                shared.setdefault(word, []).append(name)

    def digest(function, home):
        seen, reached, left = set(), set(), []

        def reach(word, at):
            for place in ([at] if word in held[at][0] else shared.get(word, [])):
                if (place, word) not in seen:
                    seen.add((place, word))
                    left.append((place, word))

        def enter(name):
            if name not in reached:
                reached.add(name)
                for word in sorted(named[name]):
                    reach(word, name)
        for name in [*common, home]:
            enter(name)
        reach(function, home)
        if "run_tests.cpp" in held:
            reach("main", "run_tests.cpp")
        while left:
            place, word = left.pop()
            enter(place)
            for text in held[place][0][word]:
                for other in WORD.findall(text):
                    reach(other, place)
        parts = [f"{name}\n{held[name][1]}" for name in sorted(reached)] + [f"{place} {word}\n" + "\n".join(held[place][0][word]) for place, word in sorted(seen)]
        return hashlib.sha256("\0".join(parts).encode()).hexdigest()
    cases = {}
    for name, function in listed:
        homes = ["run_tests.cpp"] if function in held["run_tests.cpp"][0] else shared.get(function, [])
        if len(homes) == 1:
            cases[name] = digest(function, homes[0])
    return cases


def folder_files(tree, suite):
    folder = os.path.join(tree, "tests", suite)
    return [f"tests/{suite}/{name}" for name in sorted(os.listdir(folder)) if os.path.isfile(os.path.join(folder, name))] if suite not in WITHOUT and os.path.isdir(folder) else []


def own_objects(base, suite, binary):
    """The objects of the suite's binary that read a file of its folder, in a base's snapshot (build_skip.py)."""
    folder = os.path.join(base["source"], "tests", suite) + os.sep
    return sorted(item for item, users in base["linked"].items() if binary in users and any(path.startswith(folder) for path in base["depends"].get(item, ())))


def apart(base, suite, binary, digests):
    """The digest of what the suite's own objects are built from beside its folder: their commands, and every other file."""
    folder, lines = os.path.join(base["source"], "tests", suite) + os.sep, []
    for item in own_objects(base, suite, binary):
        lines.append(f"{item} {base['commands'].get(item)}")
        for path in base["depends"][item]:
            if not path.startswith(folder):
                token = next((token + path[len(root):] for root, token in base["roots"] if path.startswith(root + os.sep)), path)
                lines.append(f"{item} {token} {digests[path]}")
    return hashlib.sha256("\n".join(sorted(lines)).encode()).hexdigest()


class Suites:
    """What the rule reads of one base: made with it, before any row's edit, each suite's part once."""

    def __init__(self, base, tree):
        self.base, self.tree, self.held, self.digests = base, tree, {}, {}
        for paths in base["depends"].values():
            for path in paths:
                if path not in self.digests and os.path.isfile(path):
                    with open(path, "rb") as file:
                        self.digests[path] = hashlib.sha256(file.read()).hexdigest()

    def of(self, suite):
        if suite not in self.held:
            self.held[suite] = (apart(self.base, suite, f"pyco-script-{suite}-tests", self.digests), cases_of(self.tree, suite))
        return self.held[suite]


def catchers(result):
    return sorted(set(re.findall(r"FAIL (\w+)", result)))


def known(previous, edit, seconds, among=None):
    """The case to run before a row's whole suite: of those its last run was caught by, on the same edit (and in `among`,
    when given), the quickest by the base's `seconds`. None for a row that was not caught, was caught by a load mark
    alone, names no case, or whose edit is another one."""
    if previous is None or previous.get("edit") != edit or not carry.caught(previous["result"]) or carry.load_only(previous["result"]):
        return None
    return min((name for name in catchers(previous["result"]) if among is None or name in among), key=lambda name: (seconds.get(name, 1e9), name), default=None)


def made(kind, suite, result, held):
    """What a run's entry keeps for this rule, or nothing where it could never carry; `held` is `Suites.of`'s."""
    if suite in WITHOUT or not kind.startswith(("pass1@", "pass2@")) or not carry.caught(result):
        return {}
    kept = {name: held[1][name] for name in catchers(result) if name in held[1]}
    return {"suite": {"apart": held[0], "cases": kept}} if kept else {}


def same(previous, held):
    """The cases that caught a row and are what they were, by their digests."""
    return {name: digest for name, digest in previous["suite"]["cases"].items() if held[1].get(name) == digest}


def rests(row, kind, previous, held):
    """Why a row's last catch can't stand for it over a change of its suite's folder, or None."""
    if row["suite"] in WITHOUT:
        return "its suite is not one the rule holds"
    if not kind.startswith(("pass1@", "pass2@")):
        return "a column's run"
    if any(path.startswith(f"tests/{row['suite']}/") for path in [row["path"]] + [edit[0] for edit in row.get("also", [])]):
        return "its edit is in its suite's folder"
    if not carry.caught(previous["result"]):
        return "its last run was no catch"
    if "suite" not in previous:
        return "its catch names no case" if not catchers(previous["result"]) else "its entry holds nothing of its cases"
    if previous["suite"]["apart"] != held[0]:
        return "its suite is built from other files beside its folder"
    if not same(previous, held):
        return "each case that caught it has changed: " + " ".join(sorted(previous["suite"]["cases"]))[:200]
    return None


def compared(before, after):
    """Each suite's cases that differ between two trees, a line a suite."""
    for suite in sorted(os.listdir(os.path.join(after, "tests"))):
        if suite in WITHOUT or not all(os.path.exists(os.path.join(tree, "tests", suite, "run_tests.cpp")) for tree in (before, after)):
            continue
        was, now = cases_of(before, suite), cases_of(after, suite)
        changed = sorted(name for name in now if name in was and was[name] != now[name])
        added = sorted(set(now) - set(was))
        if changed or added or set(was) - set(now):
            print(f"{suite}: {sum(1 for name in now if was.get(name) == now[name])} of {len(now)} cases are the same; changed: {' '.join(changed) or 'none'}; added: {' '.join(added) or 'none'}; gone: {' '.join(sorted(set(was) - set(now))) or 'none'}")
    return 0


# ---- the self-test ---------------------------------------------------------------------------------------------------

def self_test():
    failures = []
    directory = tempfile.mkdtemp(prefix="added_case_self_test_")
    case = "void %s(test::context_t *context)\n{\n    // the case\n    PYCO_SCRIPT_CHECK(context, %s);\n}\n\n"
    files = {
        "tests/made/run_tests.cpp": '// the suite\n#include "cases.h"\n\nstatic const test::case_t CASES[] = {\n    {"first", first},\n    {"second", second},\n    {"third", third},\n    {"here", here},\n};\n\n'
                                    "static void here(test::context_t *context)\n{\n    PYCO_SCRIPT_CHECK(context, true);\n}\n\nint main(int count, char **words)\n{\n    return test::run(CASES, count, words);\n}\n",
        "tests/made/cases.h": "// the cases\n#pragma once\n\nvoid first(pyco_script::test::context_t *context);\nvoid second(pyco_script::test::context_t *context);\nvoid third(pyco_script::test::context_t *context);\n\nbool runs(const char *text);\n",
        "tests/made/one_tests.cpp": '// one\n#include "cases.h"\n\nstruct row_t\n{\n    const char *text;\n};\n\nstatic const row_t ROWS[] = {\n    {"// no comment"},\n    {"b"},\n};\n\n'
                                    "static bool _all(void)\n{\n    return runs(ROWS[0].text);\n}\n\nstatic int _apart(void)\n{\n    return 2;\n}\n\n" + case % ("first", "_all()") + case % ("second", "_apart() == 2"),
        "tests/made/two_tests.cpp": '// two\n#include "cases.h"\n\nstatic int _apart(void)\n{\n    return 3;\n}\n\n' + case % ("third", "_apart() == 3 && runs(nullptr)"),
        "tests/made/programs.cpp": '// programs\n#include "cases.h"\n\nstatic int _steps(void)\n{\n    return 1;\n}\n\nbool runs(const char *text)\n{\n    return text == nullptr || _steps() == 1;\n}\n\nbool unused(void)\n{\n    return false;\n}\n',
        "library/a.h": "int a();\n",
    }

    def tree(name, changes):
        root = os.path.join(directory, name)
        for path, text in {**files, **changes}.items():
            if text is not None:
                os.makedirs(os.path.dirname(os.path.join(root, path)), exist_ok=True)
                with open(os.path.join(root, path), "w", encoding="utf-8") as file:
                    file.write(text)
        return root

    def swapped(path, *pairs):
        text = files[path]
        for old, new in pairs:
            if text.count(old) != 1:
                failures.append(f"a plant in {path} stands {text.count(old)} times: {old!r}")
            text = text.replace(old, new)
        return {path: text}
    try:
        was = cases_of(tree("was", {}), "made")
        if sorted(was) != ["first", "here", "second", "third"] or len(set(was.values())) != 4:
            failures.append(f"the cases read: {was}")
        one, two, held, runner, programs = (f"tests/made/{name}" for name in ("one_tests.cpp", "two_tests.cpp", "cases.h", "run_tests.cpp", "programs.cpp"))
        everyone = ["first", "here", "second", "third"]
        added = {**swapped(one, ("void second(", (case % ("more", "_apart() == 2")) + "void second(")), **swapped(held, ("void second(", "void more(pyco_script::test::context_t *context);\nvoid second(")),
                 **swapped(runner, ('    {"second", second},\n', '    {"more", more},\n    {"second", second},\n'))}
        for number, (what, changes, expected) in enumerate((
                ("a case added", added, []),
                ("a comment, and a blank line", swapped(one, ("// one\n", "// one, told\n\n"), ("_apart() == 2);\n}\n\n", "_apart() == 2);\n}\n\n\n")), []),
                ("a row of a table, its text what looks like a comment", swapped(one, ("// no comment", "// another")), ["first"]),
                ("a function a case reaches", swapped(one, ("return 2;", "return 1 + 1;")), ["second"]),
                ("one of its name in another file", swapped(two, ("return 3;", "return 1 + 2;")), ["third"]),
                ("a function of another file", swapped(programs, ("text == nullptr ||", "text == nullptr or")), ["first", "third"]),
                ("one it reaches there", swapped(programs, ("return 1;", "return 2 - 1;")), ["first", "third"]),
                ("one that no case reaches", swapped(programs, ("return false;", "return true;")), []),
                ("a type beside the cases", swapped(one, ("const char *text;", "const char *text;\n    int more;")), ["first", "second"]),
                ("what a file includes", swapped(programs, ('#include "cases.h"\n', '#include "cases.h"\n#include <math.h>\n')), ["first", "third"]),
                ("a header's own declaration", swapped(held, ("bool runs(const char *text);", "bool runs(const char *text, int more = 0);")), everyone),
                ("the runner's main", swapped(runner, ("test::run(CASES, count, words)", "test::run(CASES, count, words) + 0")), everyone),
                ("a macro that joins names", {**swapped(two, ("static int _apart", "#define NAME(a) a##art\nstatic int _apart"))}, ["third"]))):
            now = cases_of(tree(f"now{number}", changes), "made")
            changed = sorted(name for name in was if now.get(name) != was[name])
            if changed != expected:
                failures.append(f"{what}: changed {changed}, not {expected}")
        # What a rest names is reached: a macro's helper.
        macro = swapped(two, ("static int _apart", "#define APART() _helped()\nstatic int _helped(void)\n{\n    return 3;\n}\n\nstatic int _apart"), ("_apart() == 3", "APART() == 3"))
        deeper = {two: macro[two].replace("return 3;", "return 4 - 1;", 1)}
        if cases_of(tree("macro", macro), "made")["third"] == cases_of(tree("deeper", deeper), "made")["third"]:
            failures.append("a helper named by a macro alone is not reached")
        # The entry's other part, and each reason, on a base made by hand.
        root = tree("base", {})
        name = "tests/CMakeFiles/pyco-script-made-tests.dir/made/one_tests.cpp.o"
        base = {"source": root, "roots": [(root, "<SOURCE>")], "linked": {name: ["pyco-script-made-tests"], "library/a.cpp.o": ["pyco-script-made-tests"]}, "commands": {name: "clang -O1"},
                "depends": {name: [os.path.join(root, one), os.path.join(root, "library/a.h")], "library/a.cpp.o": [os.path.join(root, "library/a.h")]}}
        if own_objects(base, "made", "pyco-script-made-tests") != [name]:
            failures.append(f"the suite's own objects: {own_objects(base, 'made', 'pyco-script-made-tests')}")
        now = Suites(base, root).of("made")
        row = {"key": "A1", "suite": "made", "path": "library/a.h"}
        ran = "FAIL first FAIL second pyco-script-made-tests: 4 cases, 9 checks, 2 failed (3 s)"
        entry = dict(made("pass1@debug", "made", ran, now), result=ran)

        def asked(what, expected, given=row, kind="pass1@debug", previous=entry, here=now):
            said = rests(given, kind, previous, here)
            if (said is None) != (expected is None) or expected and expected not in said:
                failures.append(f"{what}: {said}, not {expected}")

        def other(changes, command="clang -O1"):
            there = tree(f"other{len(os.listdir(directory))}", changes)
            return Suites({**base, "source": there, "roots": [(there, "<SOURCE>")], "commands": {name: command}, "depends": {item: [path.replace(root, there) for path in paths] for item, paths in base["depends"].items()}}, there).of("made")
        times = {"first": 2.0, "second": 0.1, "third": 0.5, "here": 9.0}
        four = {"edit": "e", "result": "FAIL first FAIL here FAIL second FAIL third pyco-script-made-tests: 4 cases, 9 checks, 4 failed (3 s)"}
        for what, given, wanted in (("the quickest of four", (four, "e", times), "second"), ("a case with no time goes last", (four, "e", {"here": 1.0}), "here"), ("the quickest of those that are the same", (four, "e", times, {"first", "here"}), "first"),
                                    ("none of them the same", (four, "e", times, {"more"}), None), ("an edit rewritten", (four, "f", times), None), ("a row with no last run", (None, "e", times), None),
                                    ("a row that was not caught", (dict(four, result="pyco-script-made-tests: 4 cases, 9 checks, 0 failed (3 s)"), "e", times), None),
                                    ("a stop that names no case", (dict(four, result="* thread #1, stop reason = EXC_BREAKPOINT (3 s)"), "e", times), None),
                                    ("a limit's catch", (dict(four, result="FAIL first pyco-script-made-tests: case first passed its time limit, so the run ends (61 s)"), "e", times), None)):
            if known(*given) != wanted:
                failures.append(f"the known case, {what}: {known(*given)}, not {wanted}")
        asked("nothing changed", None)
        asked("a case added", None, here=other(added))
        asked("one of the two that caught it changed", None, here=other(swapped(one, ("return 2;", "return 1 + 1;"))))
        asked("both changed", "each case that caught it has changed: first second", here=other(swapped(one, ("return 2;", "return 1 + 1;"), ("// no comment", "// another"))))
        asked("a library header changed", "other files beside its folder", here=other({"library/a.h": "long a();\n"}))
        asked("another command", "other files beside its folder", here=other({}, "clang -O2"))
        asked("an edit in the folder", "its edit is in its suite's folder", given=dict(row, also=[(one, "a", "b")]))
        asked("a column", "a column's run", kind="fuzz@sanitize")
        asked("the generator's suite", "not one the rule holds", given=dict(row, suite="generator"))
        for what, result, expected in (("a row not caught", "pyco-script-made-tests: 4 cases, 9 checks, 0 failed (3 s)", "no catch"), ("a stop that names no case", "PYCO_SCRIPT_ASSERT failed: a.cpp:9: false", "names no case"),
                                       ("a case the list has not", "FAIL gone pyco-script-made-tests: 4 cases, 9 checks, 1 failed (3 s)", "holds nothing of its cases")):
            asked(what, expected, previous=dict(made("pass1@debug", "made", result, now), result=result))
        if made("generator@sanitize", "made", ran, now) or made("pass1@debug", "generator", ran, now) or same(entry, other(swapped(one, ("return 2;", "return 1 + 1;")))).keys() != {"first"}:
            failures.append("what an entry keeps, or the cases that are the same")
    finally:
        shutil.rmtree(directory)
    for failure in failures:
        print(f"added_case self-test: FAILED: {failure}")
    print("added_case self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 1 if failures else 0


if __name__ == "__main__":
    if sys.argv[1:] == ["self-test"]:
        sys.exit(self_test())
    if len(sys.argv) == 3:
        sys.exit(compared(sys.argv[1], sys.argv[2]))
    sys.exit("added_case: `self-test`, or an older tree and a newer one")
