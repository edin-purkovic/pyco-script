#!/usr/bin/env python3
# preflight.py <source tree> [rows:<rows file>]: the checks that need no compile, run on the source tree itself before
# a run copies or builds from it (pyco-62's guard, after table102c's void base builds): the tree's own column check, its
# file list the build's own (cmake/pyco_script_column_files.cmake, read by the check when no FILES is given); and, given
# a rows file, every row's edit and each of its `also` edits applying exactly once to the tree. Prints PREFLIGHT PASSED,
# or PREFLIGHT FAILED and each failure by its file and line or its row, and exits 0 or 1. A run refuses to start on 1.
import os
import subprocess
import sys

source = os.path.abspath(sys.argv[1])
rows_file = next((argument[5:] for argument in sys.argv[2:] if argument.startswith("rows:")), None)
failures = []

check = subprocess.run(["cmake", f"-DROOT={source}", "-P", os.path.join(source, "cmake", "pyco_script_column_check.cmake")], capture_output=True, text=True)
if check.returncode != 0:
    lines = [line.strip() for line in (check.stdout + check.stderr).split("\n") if line.strip()]
    failures.append("the column check: " + " | ".join(line for line in lines if not line.startswith("CMake Error") and "(message)" not in line))

if rows_file:
    # The rows files as the harness reads them: `row(...)` records each edit, a later row of the same key replacing an
    # earlier one only when it says it rewrites it, and RETIRED keys leave theirs out.
    rows = {}
    retired = {}

    # AQ40's renames, as the harness reads them (reversions_003_11_1.py's RENAMED).
    renamed = {f"pyco-script/src/{module}/{name}.cpp": f"pyco-script/src/{module}/{module}_{name}.cpp" for module, name in (("api", "calls"), ("semantic", "calls"), ("ir", "dump"), ("semantic", "dump"), ("syntax", "dump"), ("bytecode", "program"), ("semantic", "program"), ("bytecode", "verifier"), ("ir", "verifier"))}

    def row(name, path, old, new, flagged=False, suite_name="semantic", preset="debug", rewritten=False, ctest=None, also=()):
        key = name.split(" ")[0]
        path = renamed.get(path, path)
        also = [(renamed.get(edit[0], edit[0]),) + tuple(edit[1:]) for edit in also]
        if key in rows and not rewritten:
            failures.append(f"row {key}: defined twice without `rewritten`")
        rows[key] = (name, [(path, old)] + [(edit[0], edit[1]) for edit in also])

    def renamed_open(path, *arguments, **options):
        return open(renamed.get(path, path), *arguments, **options)

    environment = {"os": os, "row": row, "RETIRED": retired, "ROWS_FILE": os.path.abspath(rows_file), "__name__": "rows", "open": renamed_open}
    # Some rows read the tree while they are defined, as the harness runs them, from its root.
    rows_file = os.path.abspath(rows_file)
    os.chdir(source)
    exec(open(rows_file, encoding="utf-8").read(), environment)
    texts = {}
    checked = 0
    for key, (name, edits) in rows.items():
        if key in retired:
            continue
        for path, old in edits:
            if path not in texts:
                full = os.path.join(source, path)
                texts[path] = open(full, encoding="utf-8").read() if os.path.exists(full) else None
            text = texts[path]
            count = text.count(old) if text is not None else -1
            if count != 1:
                failures.append(f"row {name}: its edit of {path} matches {count} times" if count >= 0 else f"row {name}: {path} does not exist")
            checked += 1
    print(f"preflight: {len(rows) - len([key for key in rows if key in retired])} rows, {checked} edits checked against the tree")

if failures:
    print("PREFLIGHT FAILED")
    for failure in failures:
        print("  " + failure)
    sys.exit(1)
print("PREFLIGHT PASSED")
