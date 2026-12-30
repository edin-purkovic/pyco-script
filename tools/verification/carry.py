#!/usr/bin/env python3
# carry.py: when a suite's passed run stands for another (CLAUDE.md, the user's second amendment of 2026-11-03, AQ72). A
# run is a function of its binary, its seed, its arguments and the files it reads while it runs, so an entry records all
# of them with the result, and a run whose entry is alike is not made again. presets_carry.py carries a preset's suites
# by it, ctest_carry.py ctest's entries, and reversions.py a base's suites within its scratch directory.
#
# An entry: `key`, `kind`; `harness`, a digest of the tools that ran and judged it; `edit`, a digest of a row as the
# harness applies it, none for a base; `seed` and `arguments`, the suite's command line past its binary; `environment`,
# the fixed one every suite and build runs in; `toolchain`, the compiler's, the SDK's, macOS's and cmake's versions and
# the toolchain's two header directories; `link`, a digest of the binary's link line, its roots as tokens, without the
# flags that only write a side file (AQ87), and `link_whole`, the whole line's; `objects`, each object the binary links
# by its path from the build directory, with compare_code.py's fingerprint of it (every section but the debug
# information's, every relocation and its target, the external symbols, the roots as tokens); `inputs`, every
# source-tree path the run read, or that a `-D` of a linked target's build names, hashed (a directory as each file's
# relative path and bytes, sorted); then its result. The preflight holds the inputs complete: every file the tests open
# takes its path from such a macro, a scratch macro into the build directory, an argument or a listed caller
# (preflight.py's OPEN_SITES). An entry that cannot be made soundly (an unmodelled relocation, a -D path outside both
# roots, an input missing) raises Uncomparable: the suite runs and nothing is recorded for it.
#
# carry.py self-test: the decision on entries made for it, the inputs read from a flags.make made for it, and the
# fixed-length root; prints `carry self-test: passed` and exits 0, or names what failed and exits 1.
# carry.py root <directory> <name>: the path of a tree at ROOT_LENGTH characters there (AQ76), for a frozen copy. Any
# other command line is refused, exit 1.
import hashlib
import json
import os
import re
import shutil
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

# Every tree a trial, a preset or a long fuzz builds sits at a path of this length (AQ76): ASan's global descriptors
# hold the source path, padded by an amount its length sets, so a sanitize object compares alike across runs only when
# its tree's root has the same length. The path is the directory and the tree's name, padded with `_`.
ROOT_LENGTH = 200

# cmake and ctest by their paths, found once from the session's PATH: the builds run in ENVIRONMENT, whose PATH has
# neither (design §9.1).
CMAKE = shutil.which("cmake") or "/Applications/CMake.app/Contents/bin/cmake"
CTEST = shutil.which("ctest") or "/Applications/CMake.app/Contents/bin/ctest"


class Uncomparable(Exception):
    # An entry that cannot be made soundly: an unmodelled relocation, or a -D path outside both roots, or an input
    # missing. The row runs, and nothing is recorded for it.
    pass


def harness_digest():
    # The tools that run and judge a base's suite: any change of either runs it again.
    here = os.path.dirname(os.path.abspath(__file__))
    return hashlib.sha256(b"".join(open(os.path.join(here, name), "rb").read() for name in ("reversions.py", "carry.py"))).hexdigest()


def fixed_root(directory, name):
    # A tree's root at ROOT_LENGTH characters (AQ76), from the directory's real path, the one the compiler sees.
    base = os.path.join(os.path.realpath(directory), name)
    if len(base) > ROOT_LENGTH:
        raise SystemExit(f"a tree's root must be at most {ROOT_LENGTH} characters (AQ76), and {base} is {len(base)}: give a scratch directory of at most {ROOT_LENGTH - len(name) - 1} characters")
    return base + "_" * (ROOT_LENGTH - len(base))


def toolchain():
    # What builds and runs every binary: clang's version line, the SDK's version, macOS's version and build, cmake's
    # version, and the SDK's and the compiler's resource directory, whose headers every object reads. The C++ library is
    # linked dynamically, so an update of the system changes what runs and no object.
    def output(command):
        return subprocess.run(command, capture_output=True, text=True, env=ENVIRONMENT).stdout.strip()
    return {"clang": output(["xcrun", "clang", "--version"]).split("\n")[0], "sdk": output(["xcrun", "--show-sdk-version"]),
            "macos": output(["sw_vers", "-productVersion"]) + " " + output(["sw_vers", "-buildVersion"]), "cmake": output([CMAKE, "--version"]).split("\n")[0],
            "sdk_path": os.path.realpath(output(["xcrun", "--show-sdk-path"])), "resource_dir": os.path.realpath(output(["/usr/bin/c++", "-print-resource-dir"]))}


def edit_digest(entry, flag):
    # The row as the harness applies it, so a rewritten row, or a changed flag, differs.
    fields = [entry["path"], entry["old"], entry["new"], [list(edit) for edit in entry.get("also", [])], entry["flagged"], entry["suite"], entry["preset"], entry.get("ctest"), flag if entry["flagged"] else ""]
    return hashlib.sha256(json.dumps(fields).encode()).hexdigest()


_LINKS = {}


def linked_objects(build_dir, binary):
    # The objects `bin/<binary>` links, from the build's own link lines, an archive's members those its linker map
    # lists as loaded (AQ85), each map read afresh, since a row's edit may change what loads; the link lines are read
    # once per build directory, since no row edits a CMake file it carries.
    if build_dir not in _LINKS:
        _LINKS[build_dir] = compare_code.link_lines(build_dir)
    linking = compare_code.linked_by(build_dir, _LINKS[build_dir])
    return sorted(path for path, binaries in linking.items() if binary in binaries)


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
                raise Uncomparable(f"an object the comparison doesn't model, {path}: {why}")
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


def read_record(path, source_root, build_dir):
    # What a run read, from its record (AQ95: tests/test/test.cpp's `<program>.inputs`, every read of an input through
    # open_input or list_files, which the preflight holds every input site to): each file and listing in the source
    # tree, as `[kind, path from the root, extension]`, sorted; a path in the build directory is the run's own scratch,
    # left out. None when the record is missing, unfinished (no `complete`: the run ended before its summary), or names
    # a path outside the tree, so the row is keyed on every input its -D paths name.
    if not os.path.isfile(path):
        return None
    lines = open(path, encoding="utf-8", errors="replace").read().split("\n")
    while lines and lines[-1] == "":
        lines.pop()
    if not lines or lines[-1] != "complete":
        return None
    root, build = os.path.abspath(source_root), os.path.abspath(build_dir)
    items = set()
    for line in lines[:-1]:
        parts = line.split("\t")
        if len(parts) not in (2, 3) or parts[0] not in ("file", "listing") or (parts[0] == "listing") != (len(parts) == 3) or not parts[1].startswith("/"):
            return None
        full = os.path.normpath(parts[1])
        if full == build or full.startswith(build + os.sep):
            continue
        if not full.startswith(root + os.sep):
            return None
        items.add((parts[0], os.path.relpath(full, root), parts[2] if len(parts) == 3 else ""))
    return [list(item) for item in sorted(items)]


def recorded_inputs(items, source_root):
    # Each recorded input's digest as it is now: a file by its bytes, a listing by every name in its directory and
    # whether it is a directory (more than list_files keeps, so a name it would keep is never missed), either `missing`
    # when it is not there, as it may not have been when the run read it.
    digests = {}
    for kind, relative, extension in items:
        full = os.path.join(source_root, relative)
        if kind == "file":
            digests[f"file {relative}"] = hashlib.sha256(open(full, "rb").read()).hexdigest() if os.path.isfile(full) else "missing"
        elif os.path.isdir(full):
            names = sorted((entry.name, entry.is_dir(follow_symlinks=False)) for entry in os.scandir(full))
            digests[f"listing {relative} {extension}"] = hashlib.sha256(json.dumps(names).encode()).hexdigest()
        else:
            digests[f"listing {relative} {extension}"] = "missing"
    return digests


def key_inputs(entry, previous, build_dir, source_root, objects):
    # A row's inputs before its run: what its last run read, when that run's record was whole (AQ95); else every input
    # the -D paths of what it links name.
    if previous is not None and previous.get("opened") is not None:
        return dict(entry, inputs=recorded_inputs(previous["opened"], source_root), opened=previous["opened"])
    return dict(entry, inputs=run_inputs(build_dir, source_root, objects))


def inputs_read(entry, record, build_dir, source_root):
    # A row's inputs after its run, for the store: what its record says it read, or, with no whole record, every input
    # its -D paths name.
    items = read_record(record, source_root, build_dir)
    if items is None:
        return dict({name: value for name, value in entry.items() if name != "opened"}, inputs=run_inputs(build_dir, source_root, sorted(entry["objects"])))
    return dict(entry, inputs=recorded_inputs(items, source_root), opened=items)


# A link flag that only writes a file beside the binary, which nothing a suite runs reads: the linker's map (AQ85),
# whose flag made 02-1's every row rerun as "link differs", every object alike (AQ87). Left out of the key's link line,
# in each form CMake's `LINKER:` gives it: `-Xlinker -map -Xlinker <file>` (Apple's ld), `-Xlinker -Map=<file>` and the
# `-Wl,` forms.
_SIDE_FILES = re.compile(r'(?:^|\s)(?:-Xlinker\s+-map\s+-Xlinker\s+|-Xlinker\s+-Map=|-Wl,-map,|-Wl,-Map=)"?[^\s"]+\.map"?(?=\s|$)')


def link_digest(line):
    # The key's link: the link line's digest without its side files' flags.
    return hashlib.sha256(_SIDE_FILES.sub("", line).encode()).hexdigest()


def make_entry(entry, kind, flag, seed, arguments, build_dir, source_root, binary, tools, previous=None):
    objects = linked_objects(build_dir, binary)
    link = compare_code.link_line(build_dir, binary)
    if link is None:
        raise Uncomparable(f"no link line for {binary}")
    made = {"key": entry["key"], "kind": kind, "harness": harness_digest(), "edit": edit_digest(entry, flag), "seed": seed, "arguments": list(arguments), "environment": ENVIRONMENT, "toolchain": tools,
            "link": link_digest(link), "link_whole": hashlib.sha256(link.encode()).hexdigest(), "objects": object_digests(build_dir, objects)}
    return key_inputs(made, previous, build_dir, source_root, objects)


def decide(previous, current):
    # Whether `current`'s run may take `previous`'s result, and if not, why: the first field that differs, named.
    if previous is None:
        return False, "a new row"
    for field in COMPARED:
        if previous.get(field) == current.get(field):
            continue
        # An entry made before AQ87 holds the whole line's digest: alike when the whole lines are.
        if field == "link" and "link_whole" not in previous and previous.get("link") == current.get("link_whole"):
            continue
        if field in ("objects", "inputs"):
            before, after = previous.get(field, {}), current.get(field, {})
            changed = sorted(path for path in set(before) | set(after) if before.get(path) != after.get(path))
            return False, f"{field}: {len(changed)} differ, first {changed[0]}"
        return False, f"{field} differs"
    return True, f"alike in {', '.join(COMPARED)}"


# The marks of a catch that only load can make (CLAUDE.md, the second amendment of 2026-11-03): a
# time limit's, the engine's watchdog, a stop by SIGALRM or SIGKILL, a run that ended without its summary.
LOAD_MARKS = ("past its", "passed its time limit", "TIMED OUT", "ENDED BY THE ENGINE'S WATCHDOG", "SIGALRM", "SIGKILL", "ENDED WITHOUT ITS SUMMARY")


def load_only(result):
    # Whether a result is a catch whose every mark is a load mark (AQ78): each FAIL the case a time limit ended, every
    # stop a SIGALRM or a SIGKILL, and no assert, sanitizer report or runtime error. Such a catch reruns alone.
    found = re.match(r"^CARRIED from .*? \(alike in [^)]*\): (.*)$", result, re.S)
    body = found.group(1) if found else result
    if not caught(body) or not any(mark in body for mark in LOAD_MARKS):
        return False
    limited = set(re.findall(r"case (\S+) passed its time limit", body)) | set(re.findall(r"case (\S+) [^|]*?past its", body))
    fails = set(re.findall(r"FAIL (\S+)", body))
    stops = re.findall(r"stop reason = ([^*(]+)", body)
    others = (fails - limited) or [stop for stop in stops if "SIGALRM" not in stop and "SIGKILL" not in stop] or any(mark in body for mark in ("PYCO_SCRIPT_ASSERT", "runtime error", "AddressSanitizer"))
    return not others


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
    # AQ95: a row keyed on what its last run read. A file added to a directory it listed reruns it, one added to another
    # directory carries; an unfinished record, or one naming a path outside the tree, keys nothing; the run's scratch
    # in the build directory is left out.
    # AQ98: a run that finds PYCO_SCRIPT_INPUTS takes itself for a child and adds to that record, so the environment a
    # table's suites run in must never set it, or no outermost run would make its own.
    if any(name.startswith("PYCO_SCRIPT_") for name in ENVIRONMENT):
        failures.append("the suites' fixed environment sets a PYCO_SCRIPT_ variable")
    import tempfile
    root = tempfile.mkdtemp(prefix="carry_inputs_test_")
    try:
        for name in ("corpus/a.pyco", "other/b.pyco", "build/debug/scratch/c.block"):
            os.makedirs(os.path.dirname(os.path.join(root, name)), exist_ok=True)
            open(os.path.join(root, name), "w").write("x")
        record = os.path.join(root, "build/debug/bin/t.inputs")
        os.makedirs(os.path.dirname(record))
        written = [f"listing\t{root}/corpus\t.pyco", f"file\t{root}/corpus/a.pyco", f"listing\t{root}/build/debug/scratch\t.block", f"file\t{root}/build/debug/scratch/c.block"]
        open(record, "w").write("\n".join(written + ["complete"]) + "\n")
        build = os.path.join(root, "build/debug")
        made = inputs_read(changed(), record, build, root)
        if made.get("opened") != [["file", "corpus/a.pyco", ""], ["listing", "corpus", ".pyco"]]:
            failures.append(f"a run's record read as {made.get('opened')}")
        before = key_inputs(changed(), made, build, root, [])
        open(os.path.join(root, "other/d.pyco"), "w").write("y")
        if not decide(made, key_inputs(changed(), made, build, root, []))[0]:
            failures.append("a file added to a directory the run never listed made the row rerun")
        open(os.path.join(root, "corpus/e.pyco"), "w").write("z")
        after = key_inputs(changed(), made, build, root, [])
        if decide(made, after)[0] or decide(before, after)[0]:
            failures.append("a file added to a directory the run listed left the row carried")
        open(os.path.join(root, "corpus/a.pyco"), "w").write("w")
        os.remove(os.path.join(root, "corpus/e.pyco"))
        if decide(made, key_inputs(changed(), made, build, root, []))[0]:
            failures.append("a file the run read, changed, left the row carried")
        open(record, "w").write("\n".join(written) + "\n")
        unfinished = read_record(record, root, build)
        open(record, "w").write("\n".join(written + ["file\t/elsewhere/f.pyco", "complete"]) + "\n")
        if unfinished is not None or read_record(record, root, build) is not None or read_record(record + ".missing", root, build) is not None:
            failures.append("an unfinished record, one naming a path outside the tree, or none, keyed a row")
    finally:
        shutil.rmtree(root)
    # AQ87: the map's flag, in each form, changes no key, and any other flag does; an entry from before AQ87 holds the
    # whole line's digest.
    line = '/usr/bin/c++ -g -Wl,-search_paths_first "CMakeFiles/t.dir/a.cpp.o" -o <BUILD>/bin/t ../lib/x.a'
    for mapped in ('/usr/bin/c++ -g -Wl,-search_paths_first -Xlinker -map -Xlinker <BUILD>/bin/t.map "CMakeFiles/t.dir/a.cpp.o" -o <BUILD>/bin/t ../lib/x.a',
                   '/usr/bin/c++ -g -Wl,-search_paths_first -Xlinker -Map=<BUILD>/bin/t.map "CMakeFiles/t.dir/a.cpp.o" -o <BUILD>/bin/t ../lib/x.a',
                   '/usr/bin/c++ -g -Wl,-search_paths_first -Wl,-Map=<BUILD>/bin/t.map "CMakeFiles/t.dir/a.cpp.o" -o <BUILD>/bin/t ../lib/x.a',
                   '/usr/bin/c++ -g -Wl,-search_paths_first -Wl,-map,<BUILD>/bin/t.map "CMakeFiles/t.dir/a.cpp.o" -o <BUILD>/bin/t ../lib/x.a'):
        if link_digest(mapped) != link_digest(line):
            failures.append(f"a map's flag changed the link key: {mapped}")
    for other in (line.replace("-g ", "-g -fsanitize=address "), line.replace("../lib/x.a", "../lib/y.a"), line.replace("<BUILD>/bin/t ", "<BUILD>/bin/t.map ")):
        if link_digest(other) == link_digest(line):
            failures.append(f"a flag that is no side file's left the link key alike: {other}")
    def entry_of(text):
        return changed(link=link_digest(text), link_whole=hashlib.sha256(text.encode()).hexdigest())
    mapped = line.replace("-g ", "-g -Xlinker -map -Xlinker <BUILD>/bin/t.map ")
    before = changed(link=hashlib.sha256(mapped.encode()).hexdigest())  # as 02-1's entries were made
    if not decide(before, entry_of(mapped))[0]:
        failures.append("an entry from before AQ87 with the same whole line did not carry")
    if decide(before, entry_of(mapped.replace("-g ", "-g -O1 ")))[0]:
        failures.append("an entry from before AQ87 with another whole line carried")
    if not decide(entry_of(mapped), entry_of(line))[0] or decide(entry_of(line), entry_of(line.replace("-g ", "-g -O1 ")))[0]:
        failures.append("an entry after AQ87 was not judged by its link line without the map")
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
    # AQ78: a catch by load marks alone is listed; a FAIL catch, a time limit beside another FAIL, an
    # ASan stop and a pass are not listed.
    limited = "FAIL each_rule_rejects_what_breaks_it_alone pyco-script-bytecode-tests: case each_rule_rejects_what_breaks_it_alone passed its time limit, so the run ends (--case-seconds=N) (62 s)"
    killed = "* thread #1, queue = 'com.apple.main-thread', stop reason = signal SIGKILL (31 s)"
    for name, result, expected in (("a time limit's catch", limited, True), ("a SIGKILL's stop", killed, True), ("a FAIL", failed, False),
                                   ("a time limit beside another FAIL", "FAIL other_case " + limited, False), ("a pass", passed, False),
                                   ("an ASan stop", "* thread #1, queue = 'com.apple.main-thread', stop reason = Heap buffer overflow (2 s)", False),
                                   ("a carried time limit's catch", "CARRIED from /t (alike in edit): " + limited, True)):
        if load_only(result) != expected:
            failures.append(f"{name} was {'not ' if expected else ''}taken as load marks alone")
    # The fixed-length root (AQ76): two directories of other lengths give roots of one length; one too long is refused,
    # naming the length it needs.
    short, longer = fixed_root("/tmp/a", "tree0"), fixed_root("/tmp/" + "b" * 40, "generator0")
    if len(short) != ROOT_LENGTH or len(longer) != ROOT_LENGTH or not short.startswith(os.path.realpath("/tmp/a") + "/tree0"):
        failures.append(f"the fixed roots were {len(short)} and {len(longer)} characters")
    try:
        fixed_root("/tmp/" + "c" * ROOT_LENGTH, "tree0")
        failures.append("a directory too long for the fixed root was taken")
    except SystemExit as refusal:
        if f"at most {ROOT_LENGTH} characters" not in str(refusal) or f"at most {ROOT_LENGTH - 6} characters" not in str(refusal):
            failures.append(f"the refusal did not name the length it needs: {refusal}")
    for failure in failures:
        print(f"carry self-test: FAILED: {failure}")
    print("carry self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 0 if not failures else 1


def main(words):
    # The command given, or None where it is none of those above, or has too few paths.
    if words == ["self-test"]:
        return self_test()
    if words[:1] == ["root"] and len(words) == 3:
        print(fixed_root(words[1], words[2]))
        return 0
    return None


if __name__ == "__main__":
    ended = main(sys.argv[1:])
    if ended is None:
        sys.exit("carry: neither `self-test` nor `root <directory> <name>`")
    sys.exit(ended)
