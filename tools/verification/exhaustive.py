#!/usr/bin/env python3
# tools/verification/exhaustive.py: the exhaustive runs' record (plans/005-data 09 R20, R21). A run of a correctly
# rounded float32 function over every input (tools/exhaustive.cpp) is a function of the objects it is built from, and
# its result carries while each of those is the same code by AQ72's comparison (compare_code.fingerprint), and only
# then: an input left undecided with no row returns float(y) silently, so a later edit with the runs forgotten would be
# wrong on about one input in 2^23 and no suite would see it. Two runs a function (R21):
# - **the full run** (every input, minutes) judges the evaluation alone; its line stands on EVALUATION: core's
#   math_float32 (math_tables.inc compiled in), core's float environment, the reference, and the tool;
# - **the rows run** (`--rows`, seconds) holds the function's table (core/math_exceptions.cpp) to exactly the full
#   run's undecided inputs; its line stands on those and TABLES too.
# So filling a table changes the tables' object alone, and an evaluation change costs one full run.
# - `run <release build> <log directory> [function...]`: builds pyco-script-exhaustive there first, through the gate,
#   and stops when that fails (AQ310: a binary older than the objects fingerprinted would record old results under new
#   code); then each function named (by default each without a full line that still stands) through the gate's
#   `long-fuzz` group, last of all (plans/008-speed 06 W11), two threads each, from a copy of the tool at a path of the
#   run's own, under lldb with a limit; then the rows run of every function with a full line. The record (RECORD) is
#   written after each run (AQ313), so a run that dies part
#   way keeps every line it finished and `run` again takes up at the first function without one. An evaluation object
#   changed drops every line; the tables' object alone changed drops the rows lines. Each run's log is kept under
#   KEPT (snapshots/exhaustive/, gitignored, in the tree, so a restart does not empty it) and its line names it relative
#   to the tree's root with its sha256 (AQ318: a scratchpad's path in a versioned file named one machine's log, and a
#   restart emptied it).
# - `tables <release build>`: writes core/math_exceptions.inc from the full runs' row lines, each table sorted by
#   input, refused unless every full line is held, stands on the build's evaluation objects and its log, the same bytes
#   as its line's sha256, has exactly its undecided count of rows. Then `run` again: the full lines stand and the rows
#   runs judge the tables.
# - `check <release build>`: prints `exhaustive: held by <record> (...)` and exits 0 when every function's two lines
#   are held and stand on the build's objects, else `exhaustive: owed: <why>` and exits 1. snapshot.sh runs it at
#   every cut on the cut's own build (R20).
# - `self-test`: a planted constant in an evaluation object is owed for every line, one in the tables' object for the
#   rows lines alone, and the same objects are held; a kept log changed by one byte is refused; prints
#   `exhaustive self-test: passed` or what failed.
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compare_code  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
RECORD = os.path.join(HERE, "exhaustive_record.txt")
KEPT = os.path.join(ROOT, "snapshots", "exhaustive")
EXCEPTIONS = os.path.join(ROOT, "pyco-script", "src", "core", "math_exceptions.inc")
FUNCTIONS = ("sin", "cos", "tan", "asin", "acos", "atan", "exp", "exp2", "log", "log2", "log10")
EVALUATION = (
    "CMakeFiles/pyco-script-core.dir/pyco-script/src/core/math_float32.cpp.o",
    "CMakeFiles/pyco-script-core.dir/pyco-script/src/core/float_environment.cpp.o",
    "tests/CMakeFiles/pyco-script-reference.dir/reference/reference.cpp.o",
    "tests/CMakeFiles/pyco-script-exhaustive.dir/__/tools/exhaustive.cpp.o",
)
TABLES = "CMakeFiles/pyco-script-core.dir/pyco-script/src/core/math_exceptions.cpp.o"
OBJECTS = EVALUATION + (TABLES,)
FULL = re.compile(r"pyco-script-exhaustive: (\w+): (\d+) inputs \(([^)]*)\), (\d+) differing where decided, (\d+) undecided; .*: (held|NOT HELD)")
ROWS = re.compile(r"pyco-script-exhaustive: (\w+) rows: (\d+) rows, (\d+) undecided by the full run; .*: (held|NOT HELD)")
ROW = re.compile(r"^row (0x[0-9A-F]{8})u (0x[0-9A-F]{8})u$", re.M)


def fingerprints(build):
    """Each object's fingerprint, or None for one missing."""
    roots = compare_code.build_roots(build)
    found = {}
    for path in OBJECTS:
        full = os.path.join(build, path)
        found[path] = compare_code.fingerprint(full, roots) if os.path.exists(full) else None
    return found


def read_record(path=RECORD):
    """The record's fingerprints, its full lines {name: [inputs, differing, undecided, verdict, log, sha256]} and its
    rows lines {name: [rows, undecided, verdict, log, sha256]}, each log relative to the tree's root."""
    objects, full, rows = {}, {}, {}
    if not os.path.exists(path):
        return objects, full, rows
    for line in open(path, encoding="utf-8"):
        fields = line.split()
        if fields[:1] == ["object"] and len(fields) == 3:
            objects[fields[1]] = fields[2]
        elif fields[:1] == ["full"] and len(fields) == 8:
            full[fields[1]] = fields[2:]
        elif fields[:1] == ["rows"] and len(fields) == 7:
            rows[fields[1]] = fields[2:]
    return objects, full, rows


def write_record(objects, full, rows, path=RECORD):
    lines = ["# tools/verification/exhaustive_record.txt: the exhaustive runs' record (plans/005-data 09 R20, R21), written",
             "# by tools/verification/exhaustive.py run; read by its check at every cut (snapshot.sh). Each object's AQ72",
             "# fingerprint on release; each function's full run (inputs, differing where decided, undecided, verdict, log,",
             "# its sha256), standing on the evaluation's objects; its rows run (rows, undecided, verdict, log, its sha256), on",
             "# the tables' too. A log is kept under snapshots/exhaustive/, named relative to the tree's root (AQ318).",
             ""]
    lines += [f"object {name} {objects[name]}" for name in OBJECTS]
    lines += [f"full {name} {' '.join(full[name])}" for name in FUNCTIONS if name in full]
    lines += [f"rows {name} {' '.join(rows[name])}" for name in FUNCTIONS if name in rows]
    open(path, "w", encoding="utf-8").write("\n".join(lines) + "\n")


def standing(recorded, current, full, rows):
    """The lines that still stand on `current`'s objects: (full, rows, why the others fell)."""
    changed = [name for name in EVALUATION if current[name] is None or recorded.get(name) != current[name]]
    if changed:
        return {}, {}, [f"{name} differs from the record's" for name in changed]
    if current[TABLES] is None or recorded.get(TABLES) != current[TABLES]:
        return full, {}, [f"{TABLES} differs from the record's (the rows runs)"]
    return full, rows, []


def check(build, path=RECORD):
    """(held, line)."""
    recorded, full, rows = read_record(path)
    full, rows, why = standing(recorded, fingerprints(build), full, rows)
    if not why:
        why += [f"{name}'s full run has no line" for name in FUNCTIONS if name not in full]
        why += [f"{name}'s full run {fields[3]}" for name, fields in full.items() if fields[3] != "held"]
        why += [f"{name}'s rows run has no line" for name in FUNCTIONS if name in full and name not in rows]
        why += [f"{name}'s rows run {fields[2]}" for name, fields in rows.items() if fields[2] != "held"]
        why += [f"{name}'s rows run counted {fields[1]} undecided, its full run {full[name][2]}" for name, fields in rows.items()
                if name in full and fields[1] != full[name][2]]
    if why:
        return False, "exhaustive: owed: " + "; ".join(why)
    logs = sorted({os.path.dirname(fields[4]) for fields in full.values()} | {os.path.dirname(fields[3]) for fields in rows.values()})
    logs = [log + "/" for log in logs]
    rows_total = sum(int(fields[0]) for fields in rows.values())
    return True, (f"exhaustive: held by {os.path.relpath(path, ROOT)} ({len(full)} functions, every full run and rows run held, "
                  f"{rows_total} rows; logs {', '.join(logs)})")


def _gated(logs, what, command, out):
    gated = ["bash", os.path.join(HERE, "gated.sh"), os.path.join(logs, "gate.log"), what, "long-fuzz", "1"]
    with open(out, "w") as written:
        return subprocess.run(gated + command, stdin=subprocess.DEVNULL, stdout=written, stderr=subprocess.STDOUT).returncode


def _sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as read:
        for block in iter(lambda: read.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def _keep(out, kept=None):
    """Copies a run's log into KEPT: (its path relative to the tree's root, its sha256)."""
    kept = kept or KEPT
    os.makedirs(kept, exist_ok=True)
    target = os.path.join(kept, os.path.basename(out))
    shutil.copy2(out, target)
    return os.path.relpath(target, ROOT), _sha256(target)


def _kept_text(log, sha, root=None):
    """A kept log's text, or None when it is missing or not the bytes its line's sha256 names."""
    path = os.path.join(root or ROOT, log)
    if not os.path.exists(path) or _sha256(path) != sha:
        return None
    return open(path, encoding="utf-8", errors="replace").read()


def _under_lldb(limit, tool, arguments):
    return ["perl", "-e", f"alarm {limit}; exec @ARGV", "lldb", "--batch", "-o", "run", "-k", "bt 8", "-k", "process kill", "-k", "quit", "--", tool] + arguments


def run(build, logs, names):
    os.makedirs(logs, exist_ok=True)
    built = os.path.join(logs, "build.log")
    gated = ["bash", os.path.join(HERE, "gated.sh"), os.path.join(logs, "gate.log"), "exhaustive: build pyco-script-exhaustive", "dev", "1",
             "cmake", "--build", os.path.abspath(build), "-j", "4", "--target", "pyco-script-exhaustive"]
    with open(built, "w") as written:
        status = subprocess.run(gated, stdin=subprocess.DEVNULL, stdout=written, stderr=subprocess.STDOUT).returncode
    if status != 0:
        print(f"exhaustive: pyco-script-exhaustive did not build (exit {status}, {built}): nothing run, the record unchanged", flush=True)
        return 1
    tool = os.path.join(logs, "pyco-script-exhaustive")
    shutil.copy2(os.path.join(build, "bin", "pyco-script-exhaustive"), tool)
    current = fingerprints(build)
    recorded, full, rows = read_record()
    full, rows, why = standing(recorded, current, full, rows)
    for reason in why:
        print(f"exhaustive: dropped: {reason}", flush=True)
    for name in names or [name for name in FUNCTIONS if name not in full]:
        out = os.path.join(logs, f"{name}.out")
        _gated(logs, f"exhaustive {name}", _under_lldb(3600, tool, [name, "--threads=2"]), out)
        subprocess.run(["pkill", "-9", "-f", f"^{tool}( |$)"])
        match = FULL.search(open(out, encoding="utf-8", errors="replace").read())
        log, sha = _keep(out)
        if match and match.group(1) == name and match.group(3) == "every float32":
            full[name] = [match.group(2), match.group(4), match.group(5), "held" if match.group(6) == "held" else "not_held", log, sha]
        else:
            full[name] = ["0", "0", "0", "no_verdict", log, sha]
        rows.pop(name, None)
        write_record(current, full, rows)  # AQ313: a run that dies part way keeps every function it finished
        print(f"exhaustive: {name}: full {' '.join(full[name][:4])}", flush=True)
    for name in FUNCTIONS:
        if name not in full or name in rows:
            continue
        out = os.path.join(logs, f"{name}_rows.out")
        _gated(logs, f"exhaustive {name} rows", _under_lldb(600, tool, [name, "--rows", f"--undecided={full[name][2]}"]), out)
        subprocess.run(["pkill", "-9", "-f", f"^{tool}( |$)"])
        match = ROWS.search(open(out, encoding="utf-8", errors="replace").read())
        log, sha = _keep(out)
        if match and match.group(1) == name:
            rows[name] = [match.group(2), match.group(3), "held" if match.group(4) == "held" else "not_held", log, sha]
        else:
            rows[name] = ["0", full[name][2], "no_verdict", log, sha]
        write_record(current, full, rows)
        print(f"exhaustive: {name}: rows {' '.join(rows[name][:3])}", flush=True)
    write_record(current, full, rows)
    return 0


def tables(build, path=EXCEPTIONS):
    recorded, full, rows = read_record()
    full, rows, why = standing(recorded, fingerprints(build), full, rows)
    if why and not why[0].startswith(TABLES):
        print("exhaustive: tables refused: the full runs stand on other objects: " + "; ".join(why))
        return 1
    found = {}
    for name in FUNCTIONS:
        if name not in full or full[name][3] != "held":
            print(f"exhaustive: tables refused: {name}'s full run is {'missing' if name not in full else full[name][3]}")
            return 1
        text = _kept_text(full[name][4], full[name][5])
        if text is None:
            print(f"exhaustive: tables refused: {name}'s log {full[name][4]} is missing or not the bytes its sha256 names")
            return 1
        pairs = sorted((int(a, 16), int(b, 16)) for a, b in ROW.findall(text))
        if len(pairs) != int(full[name][2]) or len({a for a, _ in pairs}) != len(pairs):
            print(f"exhaustive: tables refused: {name}'s log has {len(pairs)} row lines, its full run {full[name][2]} undecided inputs")
            return 1
        found[name] = pairs
    text = open(path, encoding="utf-8").read()
    head = text[:text.index("static const")]
    body = []
    for name in FUNCTIONS:
        upper = name.upper()
        body.append(f"static const exception_t {upper}_EXCEPTIONS[] = {{")
        body += [f"    {{0x{a:08X}u, 0x{b:08X}u}}," for a, b in found[name]]
        body += ["    {0xFFFFFFFFu, 0x7FC00000u},", "};", f"constexpr uint32_t {upper}_EXCEPTION_COUNT = {len(found[name])};", ""]
    open(path, "w", encoding="utf-8").write(head + "\n".join(body))
    print(f"exhaustive: tables written to {os.path.relpath(path, ROOT)}: " + ", ".join(f"{name} {len(found[name])}" for name in FUNCTIONS))
    return 0


def self_test():
    """A planted constant in an evaluation object is owed for every line, in the tables' object for the rows alone."""
    work = tempfile.mkdtemp()
    try:
        build = os.path.join(work, "build")
        record = os.path.join(work, "record.txt")
        failed = []
        for case in ("the same objects", "an evaluation constant", "a table's constant"):
            for path in OBJECTS:
                planted = (case == "an evaluation constant" and path == EVALUATION[0]) or (case == "a table's constant" and path == TABLES)
                source = os.path.join(work, "planted.cpp")
                open(source, "w").write(f"double evaluation(double x) {{ return x * {'0.5000001' if planted else '0.5'}; }}\n")
                full = os.path.join(build, path)
                os.makedirs(os.path.dirname(full), exist_ok=True)
                subprocess.run(["xcrun", "clang++", "-c", "-O2", source, "-o", full], check=True)
            if case == "the same objects":
                write_record(fingerprints(build), {name: ["4294967296", "0", "2", "held", "log/full", "0" * 64] for name in FUNCTIONS},
                             {name: ["2", "2", "held", "log/rows", "0" * 64] for name in FUNCTIONS}, record)
            held, line = check(build, record)
            expected = {"the same objects": held,
                        "an evaluation constant": not held and EVALUATION[0] in line and TABLES not in line,
                        "a table's constant": not held and TABLES in line and EVALUATION[0] not in line}[case]
            if not expected:
                failed.append(f"{case}: {line}")
        recorded, full, rows = read_record(record)
        full, rows, _ = standing(recorded, fingerprints(build), full, rows)
        if len(full) != len(FUNCTIONS) or rows:
            failed.append("a table's constant must keep the full lines and drop the rows lines")
        out = os.path.join(work, "sin.out")
        open(out, "w").write("row 0x3F800000u 0x3F800000u\n")
        kept = os.path.join(work, "kept")
        log, sha = _keep(out, kept)
        held_text = _kept_text(os.path.basename(log), sha, kept)
        open(os.path.join(kept, "sin.out"), "w").write("row 0x3F800000u 0x3F800001u\n")
        changed_text = _kept_text(os.path.basename(log), sha, kept)
        if held_text is None or changed_text is not None or os.path.relpath(KEPT, ROOT) != os.path.join("snapshots", "exhaustive"):
            failed.append("a kept log must be read by its sha256 and refused changed by one byte")
        print("exhaustive self-test: " + ("passed" if not failed else "FAILED: " + " | ".join(failed)))
        return not failed
    finally:
        shutil.rmtree(work)


def main(arguments):
    if arguments[:1] == ["self-test"]:
        return 0 if self_test() else 1
    if arguments[:1] == ["check"] and len(arguments) == 2:
        held, line = check(arguments[1])
        print(line)
        return 0 if held else 1
    if arguments[:1] == ["tables"] and len(arguments) == 2:
        return tables(arguments[1])
    if arguments[:1] == ["run"] and len(arguments) >= 3:
        names = arguments[3:]
        unknown = [name for name in names if name not in FUNCTIONS]
        if unknown:
            print(f"exhaustive: no correctly rounded function {', '.join(unknown)}")
            return 2
        return run(arguments[1], arguments[2], names)
    print("usage: exhaustive.py run <release build> <log directory> [function...] | tables <release build> | check <release build> | self-test")
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
