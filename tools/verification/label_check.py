#!/usr/bin/env python3
# tools/verification/label_check.py: every label and note the catalogue promises, held by a case (plans/006-abstraction
# 05 R13). The spec suite's tags hold a diagnostic's code and place, never its labels or notes, so two defects of
# E0210's labels passed every example (AQ489, AQ490). A row of docs/language/diagnostics.md promises a label when its
# meaning says `label`, `labels` or `labelled`, and a note when it says `note` or `notes`.
# A promise is held when a registered case of a suite writes the diagnostic with one in its expected text, the form
# programs.cpp's listing gives (`E0201 main.pyco:4 ...`, then lines `  label ...` and `  note ...`). The cases are read
# at every run, so no list beside them names them. What that reading can't see is a line of
# tests/diagnostics/labels_unread.txt, `<code> <label|note> <mark> <reason>`:
#   case:<name>   a registered case that holds it by code, not by an expected text;
#   none:         no diagnostic has it: the word is of a loop's label, or no source reaches it;
#   later:        no source gives the code yet, the feature being a later milestone's.
# It fails on a promise held by neither; on a line whose row is gone or no longer promises it; on one a case's text
# holds, stale; on a `case:` no suite registers, or whose source no longer names the code; on a `later:` whose code the
# compiler reports; and on a line it can't read.
#
# Usage: python3 -I tools/verification/label_check.py <repository>
#        python3 -I tools/verification/label_check.py --self-test      (planted sources, each of those seen to fail)
import glob, io, os, re, shutil, sys, tempfile
from contextlib import redirect_stdout

LIST = "tests/diagnostics/labels_unread.txt"
CATALOGUE = "docs/language/diagnostics.md"
KINDS = {"label": re.compile(r"\blabel(?:s|led)?\b"), "note": re.compile(r"\bnotes?\b")}
ROW = re.compile(r"^\| ([EW]\d{4}) \| ([^|]*(?:\\\|[^|]*)*)")
FUNCTION = re.compile(r"^(?:static )?\w+ (\w+)\([^\n]*\)\n\{\n(.*?)^\}", re.S | re.M)
LITERAL = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
REGISTERED = re.compile(r'\{"(\w+)", (\w+)\}')
LINE = re.compile(r"^([EW]\d{4}) (label|note) (?:(none|later): |case:(\w+) )(\S.*)$")


def promises(text):
    """Each promise of the catalogue, (code, kind), by its rows' meanings."""
    found = set()
    for line in text.split("\n"):
        row = ROW.match(line)
        if row:
            found.update((row.group(1), kind) for kind, word in KINDS.items() if word.search(row.group(2)))
    return found


def held(sources):
    """The promises the registered cases' expected texts hold, each with the cases, and every registered case's name
    with its own source, the comments left out. `sources` is each suite's sources, its files' texts: a case is
    registered by its own suite."""
    texts, registered = {}, {}
    for files in sources:
        names = {name for text in files for name, function in REGISTERED.findall(text) if name == function}
        registered.update((name, "") for name in names)
        for text in files:
            for name, body in FUNCTION.findall(text):
                if name not in names:
                    continue
                registered[name] += re.sub(r"^\s*//[^\n]*", "", body, flags=re.M)
                for literal in LITERAL.findall(re.sub(r'"\s*\n\s*"', "", body)):
                    code = None
                    for line in literal.replace("\\n", "\n").split("\n"):
                        said = re.match(r"([EW]\d{4}) ", line)
                        part = re.match(r"  (label|note) \S", line)
                        if said:
                            code = said.group(1)
                        elif part and code:
                            texts.setdefault((code, part.group(1)), set()).add(name)
                        elif not part:
                            code = None
    return texts, registered


def check(root):
    def read(path):
        return open(path, encoding="utf-8").read()

    promised = promises(read(os.path.join(root, CATALOGUE)))
    suites = sorted({os.path.dirname(path) for path in glob.glob(os.path.join(root, "tests/*/*.cpp"))})
    texts, registered = held([[read(path) for path in sorted(glob.glob(os.path.join(suite, "*.cpp")))] for suite in suites])
    library = "\n".join(re.sub(r"//[^\n]*", "", read(path)) for path in sorted(glob.glob(os.path.join(root, "pyco-script/src/**/*.cpp"), recursive=True)))
    failures, listed = [], {}
    for number, line in enumerate(read(os.path.join(root, LIST)).split("\n"), 1):
        if not line or line.startswith("#"):
            continue
        parsed = LINE.match(line)
        if not parsed:
            failures.append(f"{LIST}:{number} is not `<code> <label|note> <none:|later:|case:name> <reason>`: {line[:100]}")
            continue
        code, kind, mark, case = parsed.group(1), parsed.group(2), parsed.group(3), parsed.group(4)
        what = f"{LIST}:{number}: {code}'s {kind}"
        if (code, kind) in listed:
            failures.append(f"{what} is listed twice")
        listed[(code, kind)] = mark or "case"
        if (code, kind) not in promised:
            failures.append(f"{what} is no promise of the catalogue's")
        elif (code, kind) in texts:
            failures.append(f"{what} is stale: {sorted(texts[(code, kind)])[0]} holds it by its text")
        if case and case not in registered:
            failures.append(f"{what} names {case}, a case no suite has")
        elif case and not re.search(rf"\b{code}\b", registered[case], re.I):
            failures.append(f"{what} names {case}, whose source no longer names {code}")
        if mark == "later" and re.search(rf"\bcode_t::{code.lower()}\b", library):
            failures.append(f"{what} is marked `later:`, and the compiler reports {code}")
    for code, kind in sorted(promised - set(texts) - set(listed)):
        failures.append(f"{code}'s {kind} is held by no case's expected text and listed in {LIST} by no line")
    if not promised:
        failures.append("no promise read from the catalogue")
    if not registered:
        failures.append("no case read from the suites")
    counts = {mark: sum(1 for value in listed.values() if value == mark) for mark in ("case", "none", "later")}
    print(f"label_check: {len(promised)} labels and notes promised by the catalogue; {len(promised & set(texts))} held by a case's expected text, "
          f"{counts['case']} by a case listed, {counts['none']} no diagnostic has, {counts['later']} a later milestone's")
    for failure in failures:
        print(f"label_check: FAILED: {failure}")
    return 1 if failures else 0


def self_test():
    rows = ("| E0201 | A name declared twice, the label pointing at the other | | x |\n| E0302 | An operator for no type; the note names `a \\| b` | | x |\n"
            "| E0406 | A `break` naming a label no loop has | | x |\n| E1902 | An annotation; the note lists them | | x |\n| E9909 | Registers, with a note | | x |\n| E0101 | A byte | label | x |\n")
    cases = ('void names_are_declared_once(test::context_t *context)\n{\n    {"twice", "x := 1", "E0201 main.pyco:2 `x`\\n  label main.pyco:1 `x` here\\n"},\n}\n\n'
             'static void helper(int x)\n{\n    "E1902 a\\n  note b\\n";\n}\n\n'
             'void operators_take_their_types(test::context_t *context)\n{\n    expect("E0302 main.pyco:2 `+`\\n"\n           "  note `string` has none\\n");\n}\n\n'
             'void limits_are_noted(test::context_t *context)\n{\n    // E9909 in a comment names nothing\n    count(context, code_t::e9909);\n}\n')
    table = '    {"names_are_declared_once", names_are_declared_once},\n    {"operators_take_their_types", operators_take_their_types},\n    {"limits_are_noted", limits_are_noted},\n'
    lines = "# a comment\nE0406 label none: a loop's label\nE1902 note later: annotations are a later milestone's\nE9909 note case:limits_are_noted by its count of notes\n"
    library = "// code_t::e1902 in a comment\nreport(code_t::e0201);\n"
    # What is planted, whether it passes, and what its failure says.
    planted = [
        ("as they stand", {}, None),
        ("a promise held by nothing", {"cases": cases.replace("  label main.pyco:1 `x` here\\n", "")}, "E0201's label is held by no case's expected text"),
        ("a case no suite registers holds nothing", {"table": table.split("\n", 1)[1]}, "E0201's label is held by no case's expected text"),
        ("a row gone from the catalogue", {"rows": rows.replace("| E0406 | A `break` naming a label no loop has | | x |\n", "")}, "E0406's label is no promise of the catalogue's"),
        ("a stale line", {"lines": lines + "E0201 label none: nobody holds it\n"}, "E0201's label is stale"),
        ("a listed case no suite has", {"lines": lines.replace("limits_are_noted", "limits_were_noted")}, "names limits_were_noted, a case no suite has"),
        ("a listed case that no longer checks the code", {"cases": cases.replace("code_t::e9909", "code_t::e9917")}, "whose source no longer names E9909"),
        ("a later code the compiler reports", {"library": library + "report(code_t::e1902);\n"}, "the compiler reports E1902"),
        ("an unmarked line", {"lines": lines.replace("none: a loop's", "a loop's")}, "is not `<code> <label|note>"),
        ("a line twice", {"lines": lines + "E0406 label none: a loop's label\n"}, "E0406's label is listed twice"),
    ]
    failures = []
    for what, changed, said in planted:
        root = tempfile.mkdtemp(prefix="label_check_")
        for path, text in ((CATALOGUE, changed.get("rows", rows)), ("tests/semantic/case_tests.cpp", changed.get("cases", cases)), ("tests/semantic/run_tests.cpp", changed.get("table", table)),
                           (LIST, changed.get("lines", lines)), ("pyco-script/src/semantic/x.cpp", changed.get("library", library))):
            os.makedirs(os.path.dirname(os.path.join(root, path)), exist_ok=True)
            open(os.path.join(root, path), "w", encoding="utf-8").write(text)
        out = io.StringIO()
        with redirect_stdout(out):
            code = check(root)
        shutil.rmtree(root)
        if code != (0 if said is None else 1) or (said is not None and said not in out.getvalue()):
            failures.append(f"{what}: exit {code}: {out.getvalue().strip()}")
    for failure in failures:
        print(f"label_check self-test: FAILED: {failure}")
    if not failures:
        print(f"label_check self-test: passed ({len(planted)} planted)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(self_test() if sys.argv[1:] == ["--self-test"] else check(sys.argv[1]))
