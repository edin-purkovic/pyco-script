#!/usr/bin/env python3
# tools/verification/ctest_carry.py: ctest's entries carried as the presets' suites are (AQ360, 005/11): an entry runs
# again only when something it runs or reads differs from its stored passed run, so a cut that changes one suite's
# binary runs that binary's entries and carries the rest. (005-11-2b's x112t ran debug's 55 and sanitize's 57 other
# entries again on carried bytes, 9 min 11 s; 005-11-2c's x112c every preset's.)
# - **An entry's key** (`ctest/<preset>/<name>`): its command and its properties (environment, working directory), each
#   path written with its root as a token, so a tree at another place compares alike; then every path the command
#   names, each by what it is:
#   - a program the build linked (`<build>/bin/<name>`): its link line's digest and its objects' fingerprints
#     (carry.py's, AQ72's comparison: every section but the debug information's, every relocation by its target, the
#     roots as tokens), and the run-time inputs its targets' -D name, as presets_carry.py keys a suite;
#   - an object or another file the build made: its fingerprint, or its bytes with the roots as tokens;
#   - a file or directory of the source tree: its bytes, a directory by every file under it (the build, .git,
#     snapshots and audit left out); the tree's root itself so, when an entry names it (rule_check.py); a Python
#     file with every module of the tree it imports, transitively, each a file beside its importer (AQ366);
#   - any other absolute path, a tool (python3, lldb, cmake): its bytes, so an update reruns the entry;
#   - a path that does not exist yet, under the build directory (an entry's own work directory): its name alone.
#   With them the toolchain (carry.py's), the harness (presets.sh, lldb_verdict.sh and this file) and the variables a
#   binary reads (presets_carry.py's VARIABLES). Anything else an entry reads must be named by its command; an entry
#   whose program reads an unnamed file would carry wrongly, so each kind above is how this repository's entries name
#   what they read (tests/CMakeLists.txt, benchmarks/CMakeLists.txt).
# - **Carried:** every field alike with a stored entry whose run passed. Said for each entry that runs, with the first
#   field that differed, as presets_carry.py says it.
# Usage (from the source tree, as presets.sh runs it):
#   python3 -I ctest_carry.py check <store> <build dir> <preset> <ctest -R regex> <ctest -E regex>
#     prints `carried <name>` or `runs <name>: <why>` a line, then `exclude <regex>`, the carried entries' names;
#   python3 -I ctest_carry.py record <store> <build dir> <preset> <ctest -R regex> <ctest -E regex> <ctest log> <label>
#     records each entry the log says passed, and each carried one with its stored label;
#   python3 -I ctest_carry.py --self-test
# CTEST_HARNESS_ALIKE=<digest> (the auditor's ruling for 12-2, presets_carry.py's PRESETS_HARNESS_ALIKE's twin): an
# entry at exactly that stored harness carries across the change when every other field is alike, said on its line.

import ast, hashlib, json, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import carry  # noqa: E402
import compare_code  # noqa: E402

VARIABLES = ("ASAN_", "UBSAN_", "LSAN_", "TSAN_", "Malloc", "PYCO_SCRIPT_", "DYLD_")
LEFT_OUT = {"build", ".git", "snapshots", "audit", "__pycache__"}
FIELDS = ("harness", "toolchain", "environment", "command", "properties", "paths")


def harness():
    digest = hashlib.sha256()
    for name in ("presets.sh", "lldb_verdict.sh", "ctest_carry.py"):
        digest.update(open(os.path.join(HERE, name), "rb").read())
    return digest.hexdigest()


def _tokened(text, roots):
    for root, token in roots:
        text = text.replace(root, token)
    return text


def _tree_digest(full):
    listed = []
    for directory, names, files in os.walk(full):
        names[:] = sorted(name for name in names if name not in LEFT_OUT)
        for name in files:
            path = os.path.join(directory, name)
            listed.append((os.path.relpath(path, full), hashlib.sha256(open(path, "rb").read()).hexdigest()))
    return hashlib.sha256(json.dumps(sorted(listed)).encode()).hexdigest()


def _imported(script):
    # The top-level module names a Python file imports, by its syntax: `import a, b` and `from a import b`.
    names = set()
    for node in ast.walk(ast.parse(open(script, encoding="utf-8").read(), script)):
        if isinstance(node, ast.Import):
            names |= {alias.name.split(".")[0] for alias in node.names}
        elif isinstance(node, ast.ImportFrom) and node.module and node.level == 0:
            names.add(node.module.split(".")[0])
    return names


def _imports_digest(script, source_root):
    # Every module of the tree a script imports, transitively (AQ366: handler_rows.py imports handler_check, which
    # imports dispatch_check, so a change to dispatch_check.py alone must rerun both entries): a module is the tree's
    # when its file lies beside the importing one, as the tools put their own directory on sys.path. By path from the
    # tree's root and bytes.
    seen = {}
    pending = [os.path.realpath(script)]
    while pending:
        current = pending.pop()
        for name in sorted(_imported(current)):
            found = os.path.join(os.path.dirname(current), name + ".py")
            if os.path.isfile(found) and found not in seen and found != os.path.realpath(script):
                seen[found] = carry.path_digest(found)
                pending.append(found)
    return {os.path.relpath(path, source_root): digest for path, digest in sorted(seen.items())}


def _path_part(path, build_dir, source_root, roots):
    # What a path the command names stands for, by its kind (the header's list).
    real = os.path.realpath(path)
    if real.startswith(build_dir + os.sep):
        relative = os.path.relpath(real, build_dir)
        if not os.path.exists(real):
            return {"made by the entry": relative}
        if relative.startswith("bin" + os.sep) and os.path.isfile(real):
            binary = os.path.basename(real)
            objects = carry.linked_objects(build_dir, binary)
            line = compare_code.link_line(build_dir, binary)
            if line is None or not objects:
                raise carry.Uncomparable(f"no link line for {binary}")
            return {"link": carry.link_digest(_tokened(line, roots)), "objects": carry.object_digests(build_dir, objects), "inputs": carry.run_inputs(build_dir, source_root, objects)}
        if real.endswith(".o"):
            return {"object": carry.object_digests(build_dir, [relative])[relative]}
        if os.path.isfile(real):
            return {"file": hashlib.sha256(_tokened(open(real, "rb").read().decode("latin-1"), roots).encode("latin-1")).hexdigest()}
        return {"directory made by the build": relative}
    if real == source_root or real.startswith(source_root + os.sep):
        if real.endswith(".py") and os.path.isfile(real):
            return {"source": carry.path_digest(real), "imports": _imports_digest(real, source_root)}
        return {"source": _tree_digest(real) if os.path.isdir(real) else carry.path_digest(real)}
    if os.path.isfile(real):
        return {"tool": hashlib.sha256(open(real, "rb").read()).hexdigest()}
    raise carry.Uncomparable(f"a path it names is neither the build's, the tree's nor a tool: {path}")


def _paths_in(words):
    # Every absolute path a command's words hold, a `-DNAME=<path>` and a `--flag=<path>` included.
    found = []
    for word in words:
        for part in re.split(r"[=;]", word):
            if part.startswith("/"):
                found.append(part)
    return found


def _entry_paths(command, properties, build_dir, source_root, roots):
    # Each path the command and its properties name, keyed tokened, by what it stands for (`_path_part`).
    paths = {}
    # A `-DWORK=<directory>` is the entry's own scratch, where it writes, emptied by it at its start: never an input,
    # whether a run before left it there or not (AQ418: the fuzzer's three entries were refused by `paths`, the
    # directory absent in a fresh tree and present after a run).
    scratch = {os.path.realpath(word[len("-DWORK="):]) for word in command if word.startswith("-DWORK=")}
    for path in _paths_in(command) + _paths_in([str(value) for value in properties.values()]):
        made = os.path.realpath(path) in scratch
        real = os.path.realpath(path) if os.path.exists(path) or made else path
        part = {"made by the entry": os.path.relpath(real, build_dir)} if made else _path_part(path, build_dir, source_root, roots)
        paths[_tokened(real, roots)] = part
    return paths


def entry(test, build_dir, source_root, preset):
    roots = [(build_dir, "@BUILD"), (source_root, "@SOURCE")]
    command = test.get("command", [])
    properties = {item["name"]: item["value"] for item in test.get("properties", []) if item["name"] in ("ENVIRONMENT", "WORKING_DIRECTORY", "WILL_FAIL", "PASS_REGULAR_EXPRESSION", "FAIL_REGULAR_EXPRESSION", "TIMEOUT")}
    paths = _entry_paths(command, properties, build_dir, source_root, roots)
    return {"key": f"ctest/{preset}/{test['name']}", "harness": harness(), "toolchain": carry.toolchain(), "environment": {name: value for name, value in sorted(os.environ.items()) if name.startswith(VARIABLES)},
            "command": [_tokened(word, roots) for word in command], "properties": json.loads(_tokened(json.dumps(properties, sort_keys=True), roots)), "paths": paths}


def harness_alike(previous, current):
    # CTEST_HARNESS_ALIKE=<digest> (the auditor's ruling, PRESETS_HARNESS_ALIKE's twin for ctest's entries): a stored
    # entry at exactly that harness is taken at the current one, every other field still compared; the reason said.
    ruled = os.environ.get("CTEST_HARNESS_ALIKE", "")
    if previous is None or not ruled or previous.get("harness") != ruled or current.get("harness") == ruled:
        return previous, ""
    return dict(previous, harness=current.get("harness")), f"carried across the harness change {ruled[:12]} to {str(current.get('harness'))[:12]}; "


def decide(previous, current):
    if previous is None:
        return False, "a new entry"
    for field in FIELDS:
        if previous.get(field) == current.get(field):
            continue
        if field == "paths":
            before, after = previous.get(field, {}), current.get(field, {})
            changed = sorted(path for path in set(before) | set(after) if before.get(path) != after.get(path))
            return False, f"paths: {len(changed)} differ, first {changed[0]}"
        return False, f"{field} differs"
    if previous.get("result") != "passed":
        return False, f"its stored run did not pass ({previous.get('result')})"
    return True, f"alike in {', '.join(FIELDS)}"


def listed(preset, include, exclude):
    words = ["ctest", "--preset", preset, "--show-only=json-v1"] + (["-R", include] if include else []) + (["-E", exclude] if exclude else [])
    shown = subprocess.run([carry.CTEST] + words[1:], capture_output=True, text=True, check=True)
    return json.loads(shown.stdout).get("tests", [])


def load(store):
    return json.load(open(store)) if os.path.exists(store) else {}


def save(store, entries):
    with open(store + ".new", "w") as out:
        json.dump(entries, out)
    os.replace(store + ".new", store)


def check(store, build_dir, preset, include, exclude):
    stored = load(store)
    carried = []
    for test in listed(preset, include, exclude):
        try:
            current = entry(test, os.path.realpath(build_dir), os.path.realpath("."), preset)
        except carry.Uncomparable as why:
            print(f"runs {test['name']}: no entry: {why}")
            continue
        previous, across = harness_alike(stored.get(current["key"]), current)
        alike, why = decide(previous, current)
        if alike:
            carried.append(test["name"])
            print(f"carried {test['name']} (from {stored[current['key']].get('table')})" + (f" {across.rstrip('; ')}" if across else ""))
        else:
            print(f"runs {test['name']}: {why}")
    print("exclude " + ("^(" + "|".join(re.escape(name) for name in carried) + ")$" if carried else ""))
    return 0


def passed_in(log):
    # The entries a ctest log says passed.
    return {match.group(1) for match in re.finditer(r"Test +#\d+: (\S+) \.+ +Passed", open(log, errors="replace").read())}


def record(store, build_dir, preset, include, exclude, log, label, carried_from):
    entries = load(store)
    passed = passed_in(log) if os.path.exists(log) else set()
    for test in listed(preset, include, exclude):
        name = test["name"]
        if name not in passed and name not in carried_from:
            continue
        try:
            made = entry(test, os.path.realpath(build_dir), os.path.realpath("."), preset)
        except carry.Uncomparable as why:
            print(f"ctest_carry: {name} not recorded: {why}")
            continue
        made["result"] = "passed"
        made["table"] = carried_from.get(name, label)
        entries[made["key"]] = made
    save(store, entries)
    return 0


def self_test():
    failures = []
    base = {"key": "ctest/dev/x", "harness": "h", "toolchain": "t", "environment": {}, "command": ["@BUILD/bin/a"], "properties": {}, "paths": {"@BUILD/bin/a": {"objects": {"a.o": "1"}}}, "result": "passed", "table": "x"}
    same = dict(base)
    if not decide(base, same)[0]:
        failures.append("an entry alike in every field must carry")
    changed = dict(base, paths={"@BUILD/bin/a": {"objects": {"a.o": "2"}}})
    alike, why = decide(base, changed)
    if alike or not why.startswith("paths: 1 differ, first @BUILD/bin/a"):
        failures.append(f"an object changed must run the entry, naming its path ({why})")
    for field, value in (("harness", "g"), ("toolchain", "u"), ("environment", {"ASAN_OPTIONS": "x"}), ("command", ["@BUILD/bin/a", "--seed=2"]), ("properties", {"ENVIRONMENT": "A=1"})):
        alike, why = decide(base, dict(base, **{field: value}))
        if alike or field not in why:
            failures.append(f"a {field} changed must run the entry ({why})")
    if decide(dict(base, result="FAILED"), same)[0]:
        failures.append("a stored run that failed must not carry")
    if decide(None, same)[0]:
        failures.append("a new entry must run")
    roots = [("/tree/build/dev", "@BUILD"), ("/tree", "@SOURCE")]
    if _tokened("/tree/build/dev/bin/a /tree/docs", roots) != "@BUILD/bin/a @SOURCE/docs":
        failures.append("the build's root must be tokened before the tree's")
    if _paths_in(["-DBINARY=/a/b", "--stamp=/c", "x", "/d;/e"]) != ["/a/b", "/c", "/d", "/e"]:
        failures.append("every absolute path a word holds must be found")
    # The harness ruling (CTEST_HARNESS_ALIKE): the named digest alone, every other field alike, said.
    os.environ["CTEST_HARNESS_ALIKE"] = "h"
    taken, across = harness_alike(base, dict(base, harness="new"))
    if not decide(taken, dict(base, harness="new"))[0] or "harness change h to new" not in across:
        failures.append("an entry differing in the named harness alone must carry, said")
    if decide(harness_alike(dict(base, harness="other"), dict(base, harness="new"))[0], dict(base, harness="new"))[0]:
        failures.append("a harness not the one named must not carry")
    if decide(harness_alike(base, dict(changed, harness="new"))[0], dict(changed, harness="new"))[0]:
        failures.append("a harness change with a path differing must not carry")
    os.environ.pop("CTEST_HARNESS_ALIKE")
    if decide(harness_alike(base, dict(base, harness="new"))[0], dict(base, harness="new"))[0]:
        failures.append("without the ruling a harness change must not carry")
    # AQ366: a script's imports, planted: a imports b, b imports c; a change to c alone changes a's key.
    import tempfile
    planted = os.path.realpath(tempfile.mkdtemp())
    try:
        for name, text in (("a.py", "import os\nimport b\n"), ("b.py", "from c import x\n"), ("c.py", "x = 1\n")):
            with open(os.path.join(planted, name), "w") as out:
                out.write(text)
        before = _path_part(os.path.join(planted, "a.py"), "/no/build", planted, [])
        if sorted(before.get("imports", {})) != ["b.py", "c.py"]:
            failures.append(f"a script's imports must be followed through the tree ({before.get('imports')})")
        with open(os.path.join(planted, "c.py"), "w") as out:
            out.write("x = 2\n")
        if _path_part(os.path.join(planted, "a.py"), "/no/build", planted, []) == before:
            failures.append("a change to a module imported through another must change the script's key")
    finally:
        for name in os.listdir(planted):
            os.remove(os.path.join(planted, name))
        os.rmdir(planted)
    # AQ794: an object of a link-time optimization's bitcode, planted, runs its entry and stops no other's.
    planted = os.path.realpath(tempfile.mkdtemp())
    try:
        with open(os.path.join(planted, "alias.o"), "wb") as out:
            out.write(b"\xde\xc0\x17\x0b" + bytes(64))
        try:
            _path_part(os.path.join(planted, "alias.o"), planted, "/no/tree", [(planted, "@BUILD")])
            failures.append("an object of bitcode must not be compared")
        except carry.Uncomparable as why:
            if "alias.o" not in str(why):
                failures.append(f"an object of bitcode must be named ({why})")
    finally:
        os.remove(os.path.join(planted, "alias.o"))
        os.rmdir(planted)
    # AQ418: an entry's `-DWORK=` directory keyed alike absent (a fresh tree) and present (after a run).
    planted = os.path.realpath(tempfile.mkdtemp())
    try:
        build = os.path.join(planted, "build")
        os.makedirs(build)
        command = ["-DWORK=" + os.path.join(build, "fuzzer-hang")]
        roots = [(build, "@BUILD"), (planted, "@SOURCE")]
        absent = _entry_paths(command, {}, build, planted, roots)
        os.makedirs(os.path.join(build, "fuzzer-hang"))
        present = _entry_paths(command, {}, build, planted, roots)
        if absent != present or absent != {"@BUILD/fuzzer-hang": {"made by the entry": "fuzzer-hang"}}:
            failures.append(f"an entry's WORK directory must be its scratch, absent or not ({absent}, {present})")
    finally:
        import shutil
        shutil.rmtree(planted)
    print("ctest_carry self-test: " + ("passed" if not failures else "; ".join(failures)))
    return 0 if not failures else 1


if __name__ == "__main__":
    arguments = sys.argv[1:]
    if arguments == ["--self-test"]:
        sys.exit(self_test())
    if len(arguments) == 6 and arguments[0] == "check":
        sys.exit(check(*arguments[1:]))
    if len(arguments) == 8 and arguments[0] == "record":
        carried = {}
        for line in sys.stdin.read().splitlines() if not sys.stdin.isatty() else []:
            match = re.match(r"carried (\S+) \(from (.*)\)$", line)
            if match:
                carried[match.group(1)] = match.group(2)
        sys.exit(record(*arguments[1:], carried))
    sys.stderr.write("usage: ctest_carry.py check <store> <build dir> <preset> <include> <exclude> | record <store> <build dir> <preset> <include> <exclude> <ctest log> <label> (the check's lines on stdin) | --self-test\n")
    sys.exit(2)
