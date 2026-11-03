#!/usr/bin/env python3
# carry.py: the reversion rows' carry (CLAUDE.md, the user's second amendment of 2026-11-03, AQ72), which reversions.py
# imports. A row's run is a function of its binary, its seed, its arguments and the files it reads while it runs, so a
# table records, for each row and each kind of run it made (pass 1, pass 2, a row on another preset, the fuzz column,
# the generator's column), an entry of all of them with the result; and the next table, given that store, builds each
# row as it always does, makes the entry again, and runs only a row whose entry differs. Nothing here runs a suite.
#
# An entry: `key`, `kind`; `harness`, a digest of the code that judges a run (reversions.py, carry.py, compare_code.py);
# `edit`, a digest of the row as the harness applies it; `seed` and `arguments`, the suite's command line past its
# binary; `environment`, the fixed one every suite runs in; `toolchain`, the compiler's, the SDK's and macOS's
# versions; `link`, a digest of the binary's link line, its roots as tokens; `objects`, each object the
# binary links by its path from the build directory, with compare_code.py's fingerprint of it (every section but the
# debug information's, every relocation and its target, the external symbols, the roots as tokens); `inputs`, every
# source-tree path a `-D` of a linked target's build names, hashed (a directory as each file's relative path and bytes,
# sorted); then `result`, `table` (where that result was run) and `built_from` (the commit or snapshot the row was built
# from). The preflight holds the inputs complete: every file the tests open takes its path from such a macro, a scratch
# macro into the build directory, an argument or a listed caller (preflight.py's OPEN_SITES). An entry that cannot be
# made soundly (an unmodelled relocation, a -D path outside both roots, an input missing) raises Uncomparable: the row
# runs and nothing is recorded for it.
#
# carry.py self-test: the decision on entries made for it, and the inputs read from a flags.make made for it; prints
# `carry self-test: passed` and exits 0, or names what failed and exits 1.
import hashlib
import json
import os
import re
import subprocess
import sys

sys.dont_write_bytecode = True  # no __pycache__ in the tree
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compare_code  # noqa: E402

# The fields two entries must share for a result to carry, in the order a difference is named.
COMPARED = ("harness", "edit", "seed", "arguments", "environment", "toolchain", "link", "inputs", "objects")

# The environment every suite of a table runs in, the same in every run and recorded in its entry: the harness's own
# would let a variable (ASAN_OPTIONS, the Malloc* variables, PYCO_SCRIPT_CODE_COUNTS) change a run unseen (AQ72's
# ruling 3b). The preflight lists every getenv of the tests and the library.
# MallocNanoZone=0 is kept, as the sessions' own environment sets it, so the tables run before the carry (whose suites
# inherited it, with no sanitizer, DYLD_ or PYCO_SCRIPT_ variable) ran in this environment in every variable a test
# binary or its runtimes read.
ENVIRONMENT = {"PATH": "/usr/bin:/bin:/usr/sbin:/sbin", "HOME": os.path.expanduser("~"), "LC_ALL": "C", "TMPDIR": os.environ.get("TMPDIR", "/tmp"), "MallocNanoZone": "0"}

# The code that judges a run: a stored result is the verdict this code made (AQ72's ruling 3c). The rows files are
# the edit's.
HARNESS = ("reversions.py", "carry.py", "compare_code.py")


class Uncomparable(Exception):
    # An entry that cannot be made soundly: an unmodelled relocation, or a -D path outside both roots, or an input
    # missing. The row runs, and nothing is recorded for it.
    pass


def harness_digest():
    here = os.path.dirname(os.path.abspath(__file__))
    return hashlib.sha256(b"".join(hashlib.sha256(open(os.path.join(here, name), "rb").read()).digest() for name in HARNESS)).hexdigest()


def toolchain():
    # What builds and runs every binary: clang's version line, the SDK's version, macOS's version and build. The C++
    # library is linked dynamically, so an update of the system changes what runs and no object.
    def output(command):
        return subprocess.run(command, capture_output=True, text=True).stdout.strip()
    return {"clang": output(["xcrun", "clang", "--version"]).split("\n")[0], "sdk": output(["xcrun", "--show-sdk-version"]),
            "macos": output(["sw_vers", "-productVersion"]) + " " + output(["sw_vers", "-buildVersion"])}


def edit_digest(entry, flag):
    # The row as the harness applies it, so a rewritten row, or a changed flag, differs.
    fields = [entry["path"], entry["old"], entry["new"], [list(edit) for edit in entry.get("also", [])], entry["flagged"], entry["suite"], entry["preset"], entry.get("ctest"), flag if entry["flagged"] else ""]
    return hashlib.sha256(json.dumps(fields).encode()).hexdigest()


_LINKS = {}


def linked_objects(build_dir, binary):
    # The objects `bin/<binary>` links, from the build's own link lines, an archive's members included; the link lines
    # are read once per build directory, since no row edits a CMake file it carries.
    if build_dir not in _LINKS:
        _LINKS[build_dir] = compare_code.linked_by(build_dir)
    return sorted(path for path, binaries in _LINKS[build_dir].items() if binary in binaries)


_FINGERPRINTS = {}


def object_digests(build_dir, objects):
    # Each object's fingerprint, cached by the sha256 of its whole file and the roots it is read with, so only an
    # object a build rewrote is read again.
    roots = compare_code.build_roots(build_dir)
    digests = {}
    for path in objects:
        full = os.path.join(build_dir, path)
        key = (hashlib.sha256(open(full, "rb").read()).hexdigest(), tuple(roots))
        if key not in _FINGERPRINTS:
            try:
                _FINGERPRINTS[key] = compare_code.fingerprint(full, roots)
            except compare_code.Unmodelled as why:
                raise Uncomparable(f"an unmodelled relocation in {path}: {why}")
        digests[path] = _FINGERPRINTS[key]
    return digests


_DEFINE = re.compile(r'-D[A-Za-z_][A-Za-z0-9_]*=(?:\\?"((?:[^"\\]|\\.)*?)\\?"|(\S+))')


def defined_paths(flags_text, source_root, build_dir):
    # Every -D value of a flags.make that names a path inside the source tree but outside the build directory, as a path
    # from the source tree; a value naming the build directory is a scratch the suite writes, and is left out; a value
    # naming a path outside both is an input the carry cannot hold, so no entry is made.
    found = set()
    for match in _DEFINE.finditer(flags_text):
        value = (match.group(1) if match.group(1) is not None else match.group(2)).replace('\\"', '"')
        if not value.startswith("/"):
            continue
        value = os.path.normpath(value)
        if value.startswith(os.path.abspath(build_dir) + os.sep) or value == os.path.abspath(build_dir):
            continue
        if value.startswith(os.path.abspath(source_root) + os.sep):
            found.add(os.path.relpath(value, source_root))
        else:
            raise Uncomparable(f"a -D path outside the source tree and the build directory: {value}")
    return found


def path_digest(full):
    # A file by its bytes; a directory by each file under it, its relative path and bytes, in sorted order. A missing
    # path makes no entry: what the suite reads in its place is not known.
    if os.path.isfile(full):
        return hashlib.sha256(open(full, "rb").read()).hexdigest()
    if not os.path.isdir(full):
        raise Uncomparable(f"a run-time input missing: {full}")
    listed = []
    for directory, _, names in os.walk(full):
        for name in names:
            path = os.path.join(directory, name)
            listed.append((os.path.relpath(path, full), hashlib.sha256(open(path, "rb").read()).hexdigest()))
    return hashlib.sha256(json.dumps(sorted(listed)).encode()).hexdigest()


def run_inputs(build_dir, source_root, objects):
    # The files the binary's suite reads at run time: the source-tree paths the -D of every target whose objects it
    # links names, each hashed.
    paths = set()
    targets = {path.split(".dir/")[0] + ".dir" for path in objects if ".dir/" in path}
    for target in sorted(targets):
        flags = os.path.join(build_dir, target, "flags.make")
        if os.path.exists(flags):
            paths |= defined_paths(open(flags, encoding="utf-8", errors="replace").read(), source_root, build_dir)
    return {path: path_digest(os.path.join(source_root, path)) for path in sorted(paths)}


def make_entry(entry, kind, flag, seed, arguments, build_dir, source_root, binary, tools):
    objects = linked_objects(build_dir, binary)
    link = compare_code.link_line(build_dir, binary)
    if link is None:
        raise Uncomparable(f"no link line for {binary}")
    return {"key": entry["key"], "kind": kind, "harness": harness_digest(), "edit": edit_digest(entry, flag), "seed": seed, "arguments": list(arguments), "environment": ENVIRONMENT, "toolchain": tools,
            "link": hashlib.sha256(link.encode()).hexdigest(), "inputs": run_inputs(build_dir, source_root, objects), "objects": object_digests(build_dir, objects)}


def decide(previous, current):
    # Whether `current`'s run may take `previous`'s result, and if not, why: the first field that differs, named.
    if previous is None:
        return False, "a new row"
    for field in COMPARED:
        if previous.get(field) == current.get(field):
            continue
        if field in ("objects", "inputs"):
            before, after = previous.get(field, {}), current.get(field, {})
            changed = sorted(path for path in set(before) | set(after) if before.get(path) != after.get(path))
            return False, f"{field}: {len(changed)} differ, first {changed[0]}"
        return False, f"{field} differs"
    return True, f"alike in {', '.join(COMPARED)}"


# A result's marks of a catch, as reversions.py has always read them.
CAUGHT = ("FAIL ", "stop reason", "PYCO_SCRIPT_ASSERT", "runtime error", "TIMED OUT", "AddressSanitizer", "ENDED BY THE ENGINE'S WATCHDOG")
_GREW = re.compile(r": (.*) grew ([0-9.]+) times for 8 times the items \(([0-9.]+) s\)$")


def caught(result):
    # A carried result is judged as the run that gave it was: its line's stored result alone.
    found = re.match(r"^CARRIED from .*? \(alike in [^)]*\): (.*)$", result, re.S)
    result = found.group(1) if found else result
    return any(text in result for text in CAUGHT)


def growth_lines(lines):
    # Of a suite's output, every growth case's failing line (`..., not linear`) and the highest `grew ... times` line.
    failing = [line.strip() for line in lines if line.startswith("FAIL ") and line.rstrip().endswith("times, not linear")]
    grew = [(float(found.group(2)), line.strip()) for line in lines for found in [_GREW.search(line.rstrip())] if found]
    return failing + ([f"the highest growth: {max(grew)[1]}"] if grew else [])


def load(path):
    # A store, by key and kind: {(key, kind): entry}.
    stored = json.load(open(path, encoding="utf-8"))
    return {(entry["key"], entry["kind"]): entry for entry in stored["entries"]}


def self_test():
    failures = []
    base = {"key": "V1", "kind": "pass1", "harness": "h", "edit": "e", "seed": 20261025, "arguments": ["--without-growth", "--case-times", "--seed=20261025"], "environment": ENVIRONMENT,
            "toolchain": {"clang": "c", "sdk": "s", "macos": "m"}, "link": "l", "inputs": {}, "objects": {"pyco-script/libpyco_script.a(x.o)": "a", "tests/CMakeFiles/t.dir/y.cpp.o": "b"}}

    def changed(**fields):
        entry = json.loads(json.dumps(base))
        entry.update(fields)
        return entry

    if decide(base, changed()) != (True, "alike in " + ", ".join(COMPARED)):
        failures.append("an entry alike in every field did not carry")
    carried, why = decide(base, changed(objects={"pyco-script/libpyco_script.a(x.o)": "a", "tests/CMakeFiles/t.dir/y.cpp.o": "c"}))
    if carried or why != "objects: 1 differ, first tests/CMakeFiles/t.dir/y.cpp.o":
        failures.append(f"an object whose fingerprint differs gave {carried}, {why}")
    spec = changed(inputs={"docs/language": "d1"})
    carried, why = decide(spec, changed(inputs={"docs/language": "d2"}))
    if carried or why != "inputs: 1 differ, first docs/language":
        failures.append(f"a spec row whose docs changed gave {carried}, {why}")
    for name, fields in (("a rewritten row", {"edit": "f"}), ("another seed", {"seed": 1}), ("pass 2's arguments against pass 1's", {"arguments": ["--case-times", "--seed=20261025"]}),
                         ("another macOS", {"toolchain": {"clang": "c", "sdk": "s", "macos": "n"}}), ("another link line", {"link": "m"}),
                         ("another environment", {"environment": dict(ENVIRONMENT, ASAN_OPTIONS="detect_leaks=0")}), ("another harness", {"harness": "i"})):
        if decide(base, changed(**fields))[0]:
            failures.append(f"{name} carried")
    if decide(None, base) != (False, "a new row"):
        failures.append("a row the store does not hold carried")
    flags = ('CXX_DEFINES = -DPYCO_SCRIPT_DOCS_DIRECTORY=\\"/src/docs/language\\" -DPYCO_SCRIPT_RUNNER_SCRATCH=\\"/src/build/debug/tests\\" '
             '-DPYCO_SCRIPT_LIBRARY_MODULES=\\"core source\\" -DPYCO_SCRIPT_TEST_EXPECTS_ASSERTS=1 -DOUTSIDE=\\"/elsewhere/x\\"\n')
    try:
        defined_paths(flags, "/src", "/src/build/debug")
        failures.append("a -D path outside both roots was dropped, not refused")
    except Uncomparable:
        pass
    found = defined_paths(flags.replace(' -DOUTSIDE=\\"/elsewhere/x\\"', ""), "/src", "/src/build/debug")
    if found != {"docs/language"}:
        failures.append(f"the inputs read from a flags.make were {sorted(found)}")
    try:
        path_digest("/nonexistent/pyco-script-carry-self-test")
        failures.append("a missing input was hashed, not refused")
    except Uncomparable:
        pass
    # A result with its growth lines is judged as it was without them (the auditor's, at 01-2b).
    output = ["pyco-script-ir-tests: the IR verifier grew 7.9 times for 8 times the items (0.120 s)", "pyco-script-ir-tests: 40 cases, 2369 checks, 0 failed"]
    passed = "pyco-script-ir-tests: 40 cases, 2369 checks, 0 failed"
    with_lines = " ".join([passed] + growth_lines(output))
    if caught(with_lines) != caught(passed) or "the highest growth:" not in with_lines:
        failures.append(f"a pass with its growth line was judged {caught(with_lines)}")
    failed_output = ["pyco-script-ir-tests: the IR verifier grew 31.0 times for 8 times the items (1.200 s)",
                     "FAIL verifying_x_scales_linearly tests/ir/scale_tests.cpp:10: the IR verifier: 65536 items took 1.200 s, and 8192 took 0.039 s: 31.0 times, not linear"]
    failed = "FAIL verifying_x_scales_linearly pyco-script-ir-tests: 40 cases, 2369 checks, 1 failed"
    with_lines = " ".join([failed] + growth_lines(failed_output))
    if caught(with_lines) != caught(failed) or "31.0 times, not linear" not in with_lines:
        failures.append(f"a catch with its growth lines was judged {caught(with_lines)}")
    if caught("CARRIED from /t (alike in edit): " + passed) or not caught("CARRIED from /t (alike in edit): " + failed):
        failures.append("a carried result was not judged as its stored result")
    for failure in failures:
        print(f"carry self-test: FAILED: {failure}")
    print("carry self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 0 if not failures else 1


if __name__ == "__main__" and sys.argv[1:] == ["self-test"]:
    sys.exit(self_test())
