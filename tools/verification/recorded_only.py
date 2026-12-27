#!/usr/bin/env python3
# recorded_only.py: whether a reversion row's result may stand for the same row once the compile-time VM's charges are
# recorded again (006/05-3, the auditor's ruling of 2026-12-25). A recording changes figures alone, and every binary that
# links the compile-time VM with them, so by the code rule (carry.py) every row of those suites would run again.
#
# reversions.py's `recorded:<tree>` names the tree the store's rows ran on; `restates:<script>` the script that restates
# the counts the tests write by hand. A row carries over the recording when all of these hold, and runs otherwise:
# - **The trees differ in what a recording writes alone** (`held`), or the table doesn't start. vm_compile_time.h must be,
#   byte for byte, what charge_measure.py's recorder makes of the old header with the new one's figures, so a limit, a
#   shift, a size or a line of code is refused. constant_kinds.inc differs in its kinds' statements alone, and
#   constant_rows.inc in the kinds its lines name. Any other file is what the script given makes of the old one, or is
#   under docs/ or tools/verification/, which no suite is built from: what of them a suite reads is one of its inputs,
#   which the code rule compares, and the harness's judging code has its own digest.
# - **The entry was made on that very tree:** it holds the digest of the tree its row ran on (`tree`), and one made on any
#   other, or that holds none, runs again (AQ668: an object that reads the header may differ by its own source too, and
#   nothing else in an entry says which tree it came from). One the code rule carried onto that tree has its digest
#   (`kept`).
# - **The row's binary is the same but for what compiles from those files** (build_skip.py's proof, without a build).
# - **Its catch cannot rest on a charge** (`rests`). A row whose edit is in one of those files, a cost row, and a row
#   caught in a charge case, or whose run printed any line that names E9903, the step limit or a step count and that the
#   base's run did not print, its times aside (`charged`, AQ669: a value over several lines, or a detail beside a FAIL
#   line, holds it as well as the FAIL line does), runs again. A charge case is one of a file whose
#   counts are restated, or whose own code, with the functions and constants of its file it reaches, names a charge or
#   the limit. The figures move by up to twice both ways, so such a catch says nothing of another table.
# - **It is not its suite's sample:** one row of each suite and kind, drawn with the table's seed from those that would
#   carry, runs again. One caught by other cases, or not caught, reruns every row of its suite that this rule carried
#   (reversions.py), and so does a drawn row of a milestone's table that is not caught.
# Usage: python3 -I recorded_only.py <old tree> <new tree> [<restating script>]   what differs, or why it is refused
#        python3 -I recorded_only.py self-test
import collections
import glob
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True  # no __pycache__ in the tree
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import carry  # noqa: E402
import charge_measure  # noqa: E402

ASIDE = ("docs/", "tools/verification/")
NOT_SOURCES = ("build", ".git", "__pycache__", "snapshots", "audit", "plans")
NAMES_A_CHARGE = re.compile(r"E9903|STEPS_PER_1024|\b(?:compile_time|charges)::(?:STEPS|TEST_STEPS|FIXED_\w+|fixed_row|steps_\w+)\b")
NAMES_A_COUNT = re.compile(r"E9903|steps|step limit", re.I)
# A time as a case prints one, a fraction beside its unit: no count is written so.
A_TIME = re.compile(r"\b\d+\.\d+(?= (?:s|ms|us|ns)\b)")
TIMED = re.compile(r"^pyco-script-\S+-tests: case \S+ (?:took|uses seed) ")
FUNCTION = re.compile(r"^( {0,8})(?!return\b|else\b|if\b|for\b|while\b|switch\b)[\w\[][^\n;{}=]*?\b(\w+)\([^;{}]*?\)(?: const)?\n\1\{\n(.*?)^\1\}", re.S | re.M)
VALUE = re.compile(r"^( {0,8})(?:static |constexpr |const |inline )[^\n;(]*?\b(\w+)(?:\[[^\]\n]*\])* = (.*?);$", re.S | re.M)
REGISTERED = re.compile(r'\{"(\w+)", (\w+)\}')


class Refused(Exception):
    pass


def files_of(tree):
    found = {}
    for directory, folders, names in os.walk(tree):
        folders[:] = [name for name in folders if name not in NOT_SOURCES or directory != tree and name != "__pycache__"]
        for name in names:
            path = os.path.join(directory, name)
            if name == ".DS_Store":
                continue
            with open(path, "rb") as file:
                found[os.path.relpath(path, tree)] = hashlib.sha256(file.read()).hexdigest()
    return found


def tree_digest(tree):
    return hashlib.sha256("".join(f"{digest}  {path}\n" for path, digest in sorted(files_of(tree).items())).encode()).hexdigest()


def charged_lines(output):
    """The lines of a suite's whole output that name a charge, a FAIL line's case and place aside, each once; a time in
    one blank, since no two runs print the same."""
    found = {}
    for line in output.split("\n"):
        if not TIMED.match(line) and NAMES_A_COUNT.search(re.sub(r"^FAIL \w+ ?(?:\S+:\d+: )?", "", line)):
            found[A_TIME.sub("_", line.strip())[:400]] = None
    return list(found)


def _text(tree, path):
    with open(os.path.join(tree, path), encoding="utf-8") as file:
        return file.read()


def _header_held(before, after, rows):
    # The recorder itself, given the old header and the new one's figures, writes the new one.
    figures = {**charge_measure.rates_of(after), **charge_measure.tables_of(after)}
    try:
        written = charge_measure.recorded(before, rows, figures)
    except charge_measure.Refused as why:
        raise Refused(f"{charge_measure.HEADER}: {why}") from None
    if written != after:
        lines = [(made, held) for made, held in zip(written.split("\n"), after.split("\n")) if made != held] or [("", "its length")]
        raise Refused(f"{charge_measure.HEADER} differs in more than its figures: {lines[0][1].strip()[:120]!r}")


def _kinds_held(before, after):
    def rest(text):
        pieces = []
        for name, piece in charge_measure.chunks_of(text):
            if name is not None:
                _, found = charge_measure.statement_of(name, piece)
                piece = piece[:found.start()] + piece[found.end():]
            pieces.append((name, piece))
        return pieces
    if rest(before) != rest(after):
        raise Refused(f"{charge_measure.KINDS} differs in more than its kinds' statements")


def _rows_held(before, after):
    def rest(text):
        return [re.sub(r'(CONSTANT_\w+_ROW\(\w+, )"[^"]*", "[^"]*"\)', r"\1)", line) for line in text.split("\n")]
    if rest(before) != rest(after):
        raise Refused(f"{charge_measure.ROWS} differs in more than the kinds it names")


def _restated(before, after, script):
    """The files the script restates, and each one's text: run on a copy of the old tree that holds the new figures."""
    with tempfile.TemporaryDirectory(prefix="recorded_only_") as directory:
        copy = os.path.join(directory, "tree")
        shutil.copytree(before, copy, ignore=lambda folder, names: [name for name in names if folder == before and name in NOT_SOURCES or name == "__pycache__"])
        shutil.copyfile(os.path.join(after, charge_measure.HEADER), os.path.join(copy, charge_measure.HEADER))
        ran = subprocess.run([sys.executable, "-I", script, copy, os.path.join(before, charge_measure.HEADER)], capture_output=True, text=True)
        if ran.returncode != 0:
            raise Refused(f"the counts cannot be restated: {(ran.stderr.strip().split(chr(10)) or [''])[-1][:200]}")
        was, now = files_of(before), files_of(copy)
        return {path: now[path] for path in now if now[path] != was.get(path) and path != charge_measure.HEADER}


def held(before, after, script=None):
    """What a recording changed between two trees: {"recorded": its files, "aside": those no suite is built from, "tree":
    the old tree's digest, which an entry's own must be}."""
    was, now = files_of(before), files_of(after)
    differ = sorted(path for path in {*was, *now} if was.get(path) != now.get(path))
    aside = [path for path in differ if path.startswith(ASIDE)]
    recorded = [path for path in differ if path not in aside]
    if charge_measure.HEADER not in recorded:
        raise Refused(f"{charge_measure.HEADER} is the same in both, so nothing was recorded")
    if apart := [path for path in recorded if path not in was or path not in now]:
        raise Refused(f"a file added or removed: {apart[0]}")
    _header_held(_text(before, charge_measure.HEADER), _text(after, charge_measure.HEADER), _text(after, charge_measure.ROWS))
    if charge_measure.KINDS in recorded:
        _kinds_held(_text(before, charge_measure.KINDS), _text(after, charge_measure.KINDS))
    if charge_measure.ROWS in recorded:
        _rows_held(_text(before, charge_measure.ROWS), _text(after, charge_measure.ROWS))
    restated = {path: digest for path, digest in (_restated(before, after, script) if script else {}).items() if not path.startswith(ASIDE)}
    for path in recorded:
        if path not in (charge_measure.HEADER, charge_measure.KINDS, charge_measure.ROWS) and restated.pop(path, None) != now[path]:
            raise Refused(f"{path} is no file a recording writes, nor what restates its counts")
    if left := sorted(path for path in restated if restated[path] != now[path]):
        raise Refused(f"{left[0]} does not state the new figures")
    return {"recorded": recorded, "aside": aside, "tree": tree_digest(before)}


def cases_of(tree, recorded):
    """{suite: {case: why it is a charge case, or None}}, by each suite's sources (the head of this file)."""
    suites = {}
    for listed in sorted(glob.glob(os.path.join(tree, "tests", "*", "run_tests.cpp"))):
        folder = os.path.dirname(listed)
        defined = {}
        for path in sorted(glob.glob(os.path.join(folder, "*.cpp"))):
            text = _text(tree, os.path.relpath(path, tree))
            defined[path] = {found[2]: "\n".join(line for line in found[0].split("\n") if not line.strip().startswith("//")) for pattern in (VALUE, FUNCTION) for found in pattern.finditer(text)}
        cases = {}
        for name, function in REGISTERED.findall(_text(tree, os.path.relpath(listed, tree))):
            homes = [path for path, names in defined.items() if function in names]
            if len(homes) != 1:
                continue
            source = os.path.relpath(homes[0], tree)
            cases[name] = f"{source}'s counts are restated" if source in recorded else None
            seen, left = {function}, [function]
            while left and cases[name] is None:
                code = defined[homes[0]][left.pop()]
                if found := NAMES_A_CHARGE.search(code):
                    cases[name] = f"it names {found[0]}"
                    break
                reached = {word for word in re.findall(r"\b[A-Za-z_]\w+\b", code) if word in defined[homes[0]] and word not in seen}
                seen |= reached
                left += sorted(reached)
        suites[os.path.basename(folder)] = cases
    return suites


def kept(previous, here=None):
    """What a carried entry keeps of what this rule reads. A carry by the code rule has shown the row's binary, inputs and
    arguments to be those of the tree it carries on, so the entry takes that tree's digest (`here`; the auditor,
    2026-12-25). One by the framework's rule or by this one has not, and keeps the older digest; so does every later carry
    of an entry the framework's rule carried once (`framework`), whose run was on other code."""
    fields = {field: previous[field] for field in ("tree", "charged", "framework") if field in previous}
    return dict(fields, tree=here) if here is not None and "framework" not in previous else fields


def rests(row, kind, previous, cost, rule):
    """Why a row's last result can't stand for it over a recording, or None (the head of this file); `rule` is `held`'s,
    with its cases (`cases_of`)."""
    recorded, cases = rule["recorded"], rule["cases"]
    if previous.get("tree") != rule["tree"]:
        return "its entry was made on another tree" if "tree" in previous else "its entry names no tree"
    edited = [row["path"]] + [edit[0] for edit in row.get("also", [])]
    if written := [path for path in edited if path in recorded]:
        return f"its edit is in {written[0]}, which the recording writes"
    if row["key"] in cost or kind == "pass2@debug":
        return "a cost row"
    if not kind.startswith(("pass1@", "pass2@")):
        return "a column's run"
    if not carry.caught(previous["result"]):
        return "its last run was no catch"
    if "charged" not in previous:
        return "its output was not held"
    named = sorted(set(re.findall(r"FAIL (\w+)", previous["result"])))
    if not named:
        return "its catch names no case"
    for name in named:
        if name not in cases.get(row["suite"], {}):
            return f"its case {name} was not read"
        if why := cases[row["suite"]][name]:
            return f"its case {name} is a charge case: {why}"
    if previous["charged"]:
        return f"its output names a charge: {previous['charged'][0][:120]}"
    return None


# ---- the self-test ---------------------------------------------------------------------------------------------------

def _small(directory):
    """This repository's own recorded files, a test suite of four cases, and a script that restates one count."""
    tree = os.path.join(directory, "old")
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    for path in (charge_measure.HEADER, charge_measure.KINDS, charge_measure.ROWS):
        os.makedirs(os.path.dirname(os.path.join(tree, path)), exist_ok=True)
        shutil.copyfile(os.path.join(root, path), os.path.join(tree, path))
    byte = charge_measure.rates_of(_text(tree, charge_measure.HEADER))["BYTE"]
    files = {"tests/vm/run_tests.cpp": 'const test::case_t CASES[] = {\n    {"counted", counted},\n    {"plain", plain},\n    {"limited", limited},\n    {"helped", helped},\n};\n',
             "tests/vm/charge_tests.cpp": f"void counted(test::context_t *context)\n{{\n    PYCO_SCRIPT_CHECK(context, expected == {byte});\n}}\n",
             "tests/vm/other_tests.cpp": "namespace\n{\n    uint64_t _charged()\n    {\n        return charges::fixed_row(copy);\n    }\n} // namespace\n\n"
                                         "void plain(test::context_t *context)\n{\n    // E9903 in a comment\n    PYCO_SCRIPT_CHECK(context, true);\n}\n\n"
                                         'void limited(test::context_t *context)\n{\n    _refused(context, "E9903");\n}\n\nvoid helped(test::context_t *context)\n{\n    _charged();\n}\n',
             "pyco-script/src/vm/vm.cpp": "// the VM\n", "docs/a.md": "one\n"}
    for path, text in files.items():
        _write(tree, path, text)
    script = os.path.join(directory, "restate.py")
    with open(script, "w") as file:
        file.write("import re, sys\nrate = lambda path: re.search(r'STEPS_PER_1024_BYTE = (\\d+);', open(path).read())[1]\n"
                   f"tree, old = sys.argv[1:3]\npath = tree + '/tests/vm/charge_tests.cpp'\ntext = open(path).read()\nopen(path, 'w').write(text.replace('== ' + rate(old), '== ' + rate(tree + '/{charge_measure.HEADER}')))\n")
    return tree, script


def _write(tree, path, text):
    os.makedirs(os.path.dirname(os.path.join(tree, path)), exist_ok=True)
    with open(os.path.join(tree, path), "w", encoding="utf-8") as file:
        file.write(text)


def self_test():
    failures = []
    with tempfile.TemporaryDirectory(prefix="recorded_only_self_test_") as directory:
        old, script = _small(directory)
        header, rows = _text(old, charge_measure.HEADER), _text(old, charge_measure.ROWS)
        figures = {**charge_measure.rates_of(header), **charge_measure.tables_of(header)}
        fixed = next(place for place in figures if charge_measure.is_fixed(place) and "[" not in place)
        entry = next(place for place in figures if "[" in place)
        moved = {**figures, "BYTE": figures["BYTE"] + 7, "PROBE": figures["PROBE"] * 2, fixed: figures[fixed] + 1, entry: figures[entry] + 3}
        new_header = charge_measure.recorded(header, rows, moved)
        counted = _text(old, "tests/vm/charge_tests.cpp").replace(str(figures["BYTE"]), str(moved["BYTE"]))
        count = 0

        def judged(what, expected, changes, script=script):
            nonlocal count
            count += 1
            new = os.path.join(directory, f"new{count}")
            shutil.copytree(old, new)
            for path, text in {charge_measure.HEADER: new_header, "tests/vm/charge_tests.cpp": counted, **changes}.items():
                if text is None:
                    os.remove(os.path.join(new, path))
                else:
                    _write(new, path, text)
            try:
                said = "held: " + " ".join(held(old, new, script)["recorded"])
            except Refused as why:
                said = str(why)
            if expected not in said:
                failures.append(f"{what}: {said}, not {expected}")

        kinds = _text(old, charge_measure.KINDS)
        name, piece = next((name, piece) for name, piece in charge_measure.chunks_of(kinds) if name)
        _, statement = charge_measure.statement_of(name, piece)
        listed = next(line for line in rows.split("\n") if re.match(r'    CONSTANT_\w+_ROW\(\w+, "[^"]+", "', line))
        judged("a recording", f"held: {charge_measure.HEADER} tests/vm/charge_tests.cpp", {})
        judged("a recording with a document and a tool changed", "held: ", {"docs/a.md": "two\n", "tools/verification/x.py": "x\n"})
        judged("a kind's name in the rows' list", f"held: {charge_measure.HEADER} tests/vm/charge_tests.cpp {charge_measure.ROWS}", {charge_measure.ROWS: rows.replace(listed, re.sub(r'"[^"]+", "', '"loop", "', listed, count=1), 1)})
        limit = re.search(r"constexpr uint(?:32|64)_t (?!STEPS_PER_1024)\w+ = [^;]*\d[^;]*;", new_header) or re.search(r"\[bytecode::\w+\] = ", new_header)
        judged("a limit's number changed in the header", "in more than its figures", {charge_measure.HEADER: new_header.replace(limit[0], re.sub(r"\d(?=[^\d]*$)", "9", limit[0]) if re.search(r"\d(?=[^\d]*$)", limit[0]) else limit[0].replace("] = ", " + 1] = "), 1)})
        judged("a shift changed in the header", "in more than its figures", {charge_measure.HEADER: new_header.replace("1024;", "1023;", 1) if "1024;" in new_header else new_header.replace("/ 1024", "/ 1023", 1)})
        judged("a line added to the header", "in more than its figures", {charge_measure.HEADER: new_header.replace("            constexpr uint64_t STEPS_PER_1024_BYTE", "            constexpr uint64_t ADDED = 1;\n            constexpr uint64_t STEPS_PER_1024_BYTE", 1)})
        judged("a source outside the list changed", "pyco-script/src/vm/vm.cpp is no file a recording writes", {"pyco-script/src/vm/vm.cpp": "// the VM, changed\n"})
        judged("a source added", "a file added or removed: pyco-script/src/vm/more.cpp", {"pyco-script/src/vm/more.cpp": "\n"})
        judged("a source removed", "a file added or removed: pyco-script/src/vm/vm.cpp", {"pyco-script/src/vm/vm.cpp": None})
        judged("a restated file changed beside its count", "tests/vm/charge_tests.cpp is no file a recording writes", {"tests/vm/charge_tests.cpp": counted + "// more\n"})
        judged("a count not restated", "tests/vm/charge_tests.cpp does not state the new figures", {"tests/vm/charge_tests.cpp": _text(old, "tests/vm/charge_tests.cpp")})
        judged("no script given", "tests/vm/charge_tests.cpp is no file a recording writes", {}, script=None)
        judged("nothing recorded", "so nothing was recorded", {charge_measure.HEADER: header, "tests/vm/charge_tests.cpp": _text(old, "tests/vm/charge_tests.cpp")})
        judged("a kind's sizes changed", "in more than its kinds' statements", {charge_measure.KINDS: kinds.replace(piece, piece[:statement.start()] + "9" + piece[statement.start():], 1)})
        judged("a kind's statement changed", f"held: {charge_measure.HEADER} tests/vm/charge_tests.cpp {charge_measure.KINDS}",
               {charge_measure.KINDS: kinds.replace(piece, piece[:statement.start()] + re.sub(r"\d+", lambda number: str(int(number[0]) + 1), statement[0], count=1) + piece[statement.end():], 1)})
        cases = cases_of(old, ["tests/vm/charge_tests.cpp"])
        shown = {name: bool(why) for name, why in cases.get("vm", {}).items()}
        if shown != {"counted": True, "plain": False, "limited": True, "helped": True}:
            failures.append(f"the charge cases read as {shown}")
        row = {"key": "A1", "suite": "vm", "path": "pyco-script/src/vm/vm.cpp"}
        rule = {"recorded": [charge_measure.HEADER, "tests/vm/charge_tests.cpp"], "cases": cases, "tree": tree_digest(old)}
        output = "FAIL plain tests/vm/step_tests.cpp:9: made == held\npyco-script-vm-tests: case a_steps_case took 0.1 s\n%s\npyco-script-vm-tests: 4 cases, 9 checks, 1 failed\n"
        caught = {"result": "FAIL plain pyco-script-vm-tests: 4 cases, 9 checks, 1 failed (3 s)", "charged": charged_lines(output % ""), "tree": rule["tree"]}

        def asked(what, expected, given=row, kind="pass1@debug", cost=(), without=None, **changed):
            entry = {field: value for field, value in dict(caught, **changed).items() if field != without}
            said = rests(given, kind, entry, cost, rule)
            if (said is None) != (expected is None) or expected and expected not in said:
                failures.append(f"{what}: {said}, not {expected}")
        asked("a catch no charge could make", None)
        asked("a row of another preset, run whole", None, kind="pass2@sanitize")
        asked("a row whose edit is in a restated test file", "its edit is in tests/vm/charge_tests.cpp", given=dict(row, path="tests/vm/charge_tests.cpp"))
        asked("a row whose second edit is in the header", "its edit is in " + charge_measure.HEADER, given=dict(row, also=[(charge_measure.HEADER, "a", "b")]))
        asked("a row caught by E9903", "its output names a charge", charged=charged_lines("FAIL plain tests/vm/a.cpp:9: codes == wanted: E9903 is not none"))
        asked("a row caught by a step count", "its output names a charge", charged=charged_lines("FAIL plain tests/vm/a.cpp:9: run.steps == 12: 13 is not 12"))
        asked("E9903 on a line beside the FAIL line", "its output names a charge: the program: E9903 main.pyco:4", charged=charged_lines(output % "  the program: E9903 main.pyco:4"))
        asked("the step limit on a line beside the FAIL line", "its output names a charge", charged=charged_lines(output % "  ended at the step limit"))
        # A line that differs from the base's by its time alone names no charge of the row's; one by a count does.
        timed = "fib(30) on the VM: %s s, %s steps, %s ns a step"
        if charged_lines(timed % ("0.543", "2692537", "201.5")) != charged_lines(timed % ("0.612", "2692537", "227.3")):
            failures.append("a line that names steps differs by its time")
        if charged_lines(timed % ("0.543", "2692537", "201.5")) == charged_lines(timed % ("0.543", "2692538", "201.5")) or charged_lines("ended at 12 steps, 3 s") == charged_lines("ended at 13 steps, 3 s"):
            failures.append("a line that names another count of steps is taken for the same")
        # AQ668: the same row, caught the same way, on a tree whose VM was other code, beside this header's figures.
        other = os.path.join(directory, "other")
        shutil.copytree(old, other)
        _write(other, "pyco-script/src/vm/vm.cpp", "// the VM, other code\n")
        asked("an entry whose object came from another source", "its entry was made on another tree", tree=tree_digest(other))
        asked("an entry that names no tree", "its entry names no tree", without="tree")
        asked("an entry whose output was not held", "its output was not held", without="charged")
        # AQ670: the older tree's entry carried by the code rule onto the tree that is recorded, then over its recording; and
        # the same entry carried by another rule, once or at first, whose digest stays the older tree's.
        older = dict(caught, tree=tree_digest(other))
        asked("an entry the code rule carried onto the recorded tree", None, **kept(older, rule["tree"]))
        asked("one another rule carried onto it", "its entry was made on another tree", **kept(older))
        asked("one the framework's rule carried, then the code rule", "its entry was made on another tree", **kept(dict(kept(older), framework=True), rule["tree"]))
        asked("one the code rule carried whose output was not held", "its output was not held", without="charged", tree=kept({"tree": "older"}, rule["tree"])["tree"])
        if tree_digest(old) != rule["tree"] or tree_digest(other) == rule["tree"]:
            failures.append("a tree's digest must be its files' alone")
        asked("a row caught in a charge case", "its case limited is a charge case", result=caught["result"].replace("plain", "limited"))
        asked("a cost row", "a cost row", cost=("A1",))
        asked("a pass-1 miss's second pass", "a cost row", kind="pass2@debug")
        asked("a column's run", "a column's run", kind="generator@sanitize")
        asked("no catch", "no catch", result="pyco-script-vm-tests: 4 cases, 9 checks, 0 failed (3 s)")
        asked("a crash in no named case", "names no case", result="stop reason = EXC_BAD_ACCESS (code=1, address=0x0) (3 s)")
        asked("a case no source gives", "its case gone was not read", result=caught["result"].replace("plain", "gone"))
    for failure in failures:
        print(f"recorded_only self-test: FAILED: {failure}")
    print("recorded_only self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 1 if failures else 0


if __name__ == "__main__":
    if sys.argv[1:] == ["self-test"]:
        sys.exit(self_test())
    try:
        found = held(os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), sys.argv[3] if len(sys.argv) > 3 else None)
    except Refused as why:
        sys.exit(f"REFUSED: {why}")
    marked = {suite: sorted(name for name, why in cases.items() if why) for suite, cases in cases_of(os.path.abspath(sys.argv[1]), found["recorded"]).items()}
    print(f"a recording alone: {' '.join(found['recorded'])}; aside: {' '.join(found['aside']) or 'nothing'}")
    print("charge cases: " + "; ".join(f"{suite} {len(names)}: {' '.join(names)}" for suite, names in marked.items() if names))
