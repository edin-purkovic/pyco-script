#!/usr/bin/env python3
# tools/verification/rows_compile.py: each reversion row's edit compiled alone, in seconds, before a trial builds it. An
# edit that leaves a parameter unused or compares a value with itself is refused by the build's -Werror, and a trial
# learns so only after its base (006/05-2: WHL8 and VWH4, each a rerun). Every source an edit changes is compiled by the
# tree's own debug command with no object written; an edited header or .inc, by each source of its directory; and an
# edited source that another includes, by that one too, as vm.cpp by vm_compile_time.cpp, which turns on code the run's
# VM has not (006/05-3: MBC5 left a variable unused there alone, and its build failed in the milestone's table). The edit
# reaches the compiler through an overlay file (clang's -ivfsoverlay), so the tree is only read, and a run may share it.
# Usage: python3 -I rows_compile.py <tree with a configured debug build> <rows file> [<row>...|chain]
#   With no row named, the rows the file itself defines; with `chain`, every row of the files it reads too. An edit of a file no C++ source reads (a
#   script, a document) is counted and not compiled. It prints each row refused with its first errors, and ends 1.
#        python3 -I rows_compile.py --self-test <tree with a configured debug build>
#   five planted rows: one that compiles, one that compares a value with itself, one that leaves a parameter unused, one in
#   a header whose sources refuse it, and one in the VM's source that only the compile-time VM's refuses.
import concurrent.futures, json, os, re, shlex, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
flag_line = re.search(r'^FLAG = (".*")$', open(os.path.join(HERE, "reversions.py"), encoding="utf-8").read(), re.M)
renamed_line = re.search(r"^    renamed = (\{.*\})$", open(os.path.join(HERE, "preflight.py"), encoding="utf-8").read(), re.M)
if flag_line is None or renamed_line is None:
    raise SystemExit("rows_compile: the harness's FLAG or the preflight's renames are not where this reads them")
FLAG, RENAMED = eval(flag_line[1]), eval(renamed_line[1])

def read(path):
    return open(path, encoding="utf-8").read()

def rows_of(tree, rows_file):
    """Every row of the file and its chain, by key: its edits, and whether it is flagged; and the file's own keys."""
    rows = {}
    def row(name, path, old, new, flagged=False, suite_name="semantic", preset="debug", rewritten=False, ctest=None, also=()):
        rows[name.split(" ")[0]] = ([(RENAMED.get(edit[0], edit[0]), *edit[1:]) for edit in ((path, old, new), *also)], flagged)
    rows_file = os.path.abspath(rows_file)
    retired = {}
    os.chdir(tree) # some rows read the tree as they are defined
    environment = {"os": os, "row": row, "RETIRED": retired, "WITHDRAWN": {}, "ROWS_FILE": rows_file, "__name__": "rows", "open": lambda path, *rest, **named: open(RENAMED.get(path, path), *rest, **named)}
    exec(read(rows_file), environment)
    own = [key for key in re.findall(r"^row\(\s*[\"'](\w+)", read(rows_file), re.M) if key not in retired]
    return {key: row for key, row in rows.items() if key not in retired}, list(dict.fromkeys(own))

def _including(tree, commands, path):
    """The sources beside `path` that include it, a source themselves."""
    beside = [source for source in commands if os.path.dirname(source) == os.path.dirname(path) and source != path]
    return {source for source in beside if re.search(r'^#include "' + re.escape(os.path.basename(path)) + '"', read(os.path.join(tree, source)), re.M)}

def refusals(tree, commands, key, edits, flagged):
    """The errors of each source the row's edits reach, as lines; None when no C++ source reads what it edits."""
    edited = {}
    for path, old, new in edits:
        text = edited.get(path) or read(os.path.join(tree, path))
        if old not in text:
            return [f"{path}: its text is not there"]
        edited[path] = text.replace(old, new, 1)
    if flagged:
        edited[edits[0][0]] = FLAG + edited[edits[0][0]]
    sources = set()
    for path in edited:
        sources |= {path} | _including(tree, commands, path) if path in commands else {source for source in commands if os.path.dirname(source) == os.path.dirname(path)} if path.endswith((".h", ".inc")) else set()
    if not sources:
        return None
    said = []
    with tempfile.TemporaryDirectory(prefix="rows_compile_") as folder:
        roots = []
        for index, (path, text) in enumerate(edited.items()):
            planted = os.path.join(folder, f"{index}{os.path.splitext(path)[1]}")
            open(planted, "w", encoding="utf-8").write(text)
            roots.append({"name": os.path.join(tree, path), "type": "file", "external-contents": planted})
        overlay = os.path.join(folder, "overlay.json")
        json.dump({"version": 0, "use-external-names": False, "roots": roots}, open(overlay, "w"))
        for source in sorted(sources):
            words = shlex.split(commands[source]["command"])
            at = words.index("-o")
            del words[at:at + 2]
            ran = subprocess.run([word for word in words if word != "-c"] + ["-fsyntax-only", "-ivfsoverlay", overlay], cwd=commands[source]["directory"], capture_output=True, text=True, errors="replace")
            if ran.returncode != 0:
                said.append(f"{source}: " + "; ".join(re.findall(r"error: .*", ran.stderr)[:2]))
    return said

def compiled_rows(tree, rows):
    """Each row's refusals, four at a time."""
    listed = os.path.join(tree, "build/debug/compile_commands.json")
    if not os.path.exists(listed):
        raise SystemExit(f"rows_compile: no {listed}: configure the debug preset first")
    commands = {os.path.relpath(entry["file"], tree): entry for entry in json.load(open(listed))}
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        return dict(zip(rows, pool.map(lambda key: refusals(tree, commands, key, *rows[key]), rows)))

def self_test(tree):
    source, header = "pyco-script/src/ir/ir_verifier.cpp", "pyco-script/src/compile_time/compile_time.h"
    marks = "return filled == ((node.marks & CONSTANT_FILLED) != 0);"
    plants = {"compiles": (source, marks, marks[:-1] + " || filled;", False), "self": (source, marks, "return filled == filled;", True),
              "unused": (source, "node.first_leaf > table_first", "node.first_leaf > first", True),
              "header": (header, "constexpr uint64_t STEPS = ", "constexpr uint64_t STEPS_RENAMED = ", True),
              "included": ("pyco-script/src/vm/vm.cpp", "            _give_back(counter, block == nullptr ? grown : shrunk, false);", "", True)}
    said = compiled_rows(tree, {name: ([(path, old, new)], False) for name, (path, old, new, _) in plants.items()})
    wrong = [f"{name}: {said[name]}" for name, plant in plants.items() if said[name] is None or bool(said[name]) != plant[3]]
    print("rows_compile self-test: " + ("FAILED: " + " | ".join(wrong) if wrong else "passed"))
    return 1 if wrong else 0

if __name__ == "__main__":
    if sys.argv[1:2] == ["--self-test"] and len(sys.argv) == 3:
        raise SystemExit(self_test(os.path.realpath(sys.argv[2])))
    if len(sys.argv) < 3:
        raise SystemExit("usage: rows_compile.py <tree> <rows file> [<row>...|chain] | --self-test <tree>")
    tree = os.path.realpath(sys.argv[1])
    rows, own = rows_of(tree, sys.argv[2])
    named = list(rows) if sys.argv[3:] == ["chain"] else sys.argv[3:] or own
    missing = [key for key in named if key not in rows]
    if missing:
        raise SystemExit("rows_compile: no such row: " + " ".join(missing))
    said = compiled_rows(tree, {key: rows[key] for key in named})
    for key, errors in said.items():
        if errors:
            print(f"rows_compile: {key} REFUSED: " + " | ".join(errors)[:400])
    refused = sum(1 for errors in said.values() if errors)
    print(f"rows_compile: {len(said)} rows, {refused} refused, {sum(1 for errors in said.values() if errors is None)} not of C++")
    raise SystemExit(1 if refused else 0)
