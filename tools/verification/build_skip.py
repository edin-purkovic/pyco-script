#!/usr/bin/env python3
# build_skip.py: a reversion row carried without its build (snapshots/005-01-carry-design.md §9, for 01-3), which
# carry.py and reversions.py will import. Compilation is deterministic, so a row's binary is its last run's when every
# object it links but those its edit recompiles fingerprints alike in this table's base, and every object its edit
# recompiles is compiled by the same command from the same files: the edited files' bytes before the edit, every other
# file its depfile lists, and no file that could shadow one of them. Nothing here builds or runs a suite.
#
# After a worker's base build, `snapshot` takes the base as built, once per preset: every object's depfile and compile
# command, every linked object's fingerprint, the binaries' link lines. A built row leaves its objects in the build
# directory until the next build, so a row is judged against the snapshot, never the build directory as it stands.
# After a row's build, `record` gives its entry's `build` field. At the next table, `unbuilt` says whether the row may
# skip its build, and if not, why. Anything uncertain builds: an edit no compile reads (a CMake file, a preset, a
# run-time input), a depfile missing, a dependency outside both roots and the toolchain's directories, a dependency
# that holds `__has_include` (a missing file it asks about is in no depfile), an object with no compile command.
#
# build_skip.py self-test: objects compiled for it (clang -O1) in a build directory laid out as CMake's; prints
# `build_skip self-test: passed` and exits 0, or names what failed and exits 1.
import hashlib
import json
import os
import subprocess
import sys

sys.dont_write_bytecode = True  # no __pycache__ in the tree
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import carry  # noqa: E402
import compare_code  # noqa: E402

# The source tree's directories no compile reads: the build directories, the snapshots, the audit copies, git's own.
NOT_SOURCES = ("build", "snapshots", "audit", ".git", "__pycache__")


class Unknown(Exception):
    # A row whose build cannot be known equal to its last one without building it.
    pass


def depfile_paths(text):
    # A make-syntax depfile's prerequisites: continuations joined, `\ ` an escaped space, `$$` a dollar, the target
    # (everything to its first unescaped `:` and blank) left out.
    tokens, current, index = [], "", 0
    text = text.replace("\\\n", " ").replace("\\\r\n", " ")
    while index < len(text):
        character = text[index]
        if character == "\\" and index + 1 < len(text) and text[index + 1] in " #":
            current += text[index + 1]
            index += 2
            continue
        if character == "$" and text[index + 1:index + 2] == "$":
            current += "$"
            index += 2
            continue
        if character.isspace():
            if current:
                tokens.append(current)
            current = ""
        else:
            current += character
        index += 1
    if current:
        tokens.append(current)
    for position, token in enumerate(tokens):
        if token.endswith(":"):
            return tokens[position + 1:]
    raise Unknown("a depfile with no target")


def _sha256(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def _real_roots(build_dir):
    # The roots as real paths, the longer first, since the build directory may lie inside the source tree.
    return sorted(((os.path.realpath(root), token) for root, token in compare_code.build_roots(build_dir)), key=lambda pair: -len(pair[0]))


def snapshot(build_dir, tools):
    # The base as built, before any row: each object's dependencies (real paths) and compile command's digest, each
    # linked object's fingerprint, the binaries' link lines' digests; `tools` is carry.toolchain()'s, whose two header
    # directories are the toolchain's.
    roots = _real_roots(build_dir)
    source = next((root for root, token in roots if token == "<SOURCE>"), None)
    if source is None:
        raise Unknown(f"no source root in {build_dir}'s CMake cache")
    depends = {}
    for directory, _, names in os.walk(build_dir):
        for name in names:
            if name.endswith(".o.d"):
                path = os.path.join(directory, name)
                listed = depfile_paths(open(path, encoding="utf-8", errors="replace").read())
                depends[os.path.relpath(path[:-2], build_dir)] = [os.path.realpath(os.path.normpath(os.path.join(directory, item))) for item in listed]
    commands = {}
    database = os.path.join(build_dir, "compile_commands.json")
    for item in json.load(open(database)) if os.path.exists(database) else []:
        # CMake writes `output` from the top build directory, though `directory` is the target's own (a tests object:
        # `.../build/debug/tests` and `tests/CMakeFiles/...`); the object is whichever of the two has a depfile.
        candidates = [os.path.relpath(os.path.normpath(os.path.join(base, item["output"])), build_dir) for base in (build_dir, item["directory"])]
        output = next((candidate for candidate in candidates if candidate in depends), candidates[0])
        commands[output] = hashlib.sha256(compare_code._rooted(item["command"].encode(), compare_code.build_roots(build_dir))).hexdigest()
    # Every archive member, never the maps' (AQ85): a row's edit may make its binary load a member the base's map
    # leaves out, so the base's map can't say what the row links.
    linked = compare_code.linked_by(build_dir, maps=False)
    binaries = sorted({binary for users in linked.values() for binary in users})
    # Only the objects this build made are fingerprinted: a preset's base builds one suite's target, and an object of
    # another is not there, so it has no fingerprint here and a row linking it builds.
    built = sorted(path for path in linked if os.path.exists(os.path.join(build_dir, path)))
    # Each link line's digest as carry.py keys an entry's `link` (AQ419): without the linker map's side-file flags
    # (AQ87), so a skipped row's entry and a built one's compare alike. A raw digest here left every skip refused by
    # `link differs` at carry.decide, 120 rows built only to compare at 006-01-2d's table.
    links = {}
    for binary in binaries:
        line = compare_code.link_line(build_dir, binary)
        if line is not None:
            links[binary] = carry.link_digest(line)
    return {"build": os.path.realpath(build_dir), "source": source, "roots": roots, "system": {field: tools[field] for field in ("sdk_path", "resource_dir")}, "depends": depends,
            "commands": commands, "linked": linked, "fingerprints": carry.object_digests(build_dir, built), "links": links}


def edited_files(row):
    # The files a row's edits touch, as paths from the source tree.
    return sorted({row["path"]} | {edit[0] for edit in row.get("also", [])})


def _token(path, base):
    # A dependency as a path from its root's token, or None for a header of the toolchain's; any other path is one the
    # carry cannot hold.
    for root, token in base["roots"]:
        if path == root or path.startswith(root + os.sep):
            return token + path[len(root):]
    for root in base["system"].values():
        if path.startswith(root + os.sep):
            return None
    raise Unknown(f"a dependency outside both roots and the toolchain's: {path}")


def _untoken(token, base):
    for root, name in base["roots"]:
        if token == name or token.startswith(name + "/"):
            return root + token[len(name):]
    raise Unknown(f"a dependency of no root: {token}")


def recompiled_by(base, edited, binary):
    # The objects make recompiles for the edit into `binary`: each it links whose depfile in the base lists an edited
    # file (another target's objects are not built for it, and their depfiles may be another row's). An edit no
    # compile reads is not a row that can skip its build: a CMake file or a preset (the base's link lines and commands
    # are then not the row's), or a run-time input.
    wanted = {os.path.realpath(os.path.join(base["source"], path)) for path in edited}
    for path in edited:
        name = os.path.basename(path)
        if name in ("CMakeLists.txt", "CMakePresets.json") or name.endswith(".cmake"):
            raise Unknown(f"an edit to the build's configuration: {path}")
    read = {item for owner, listed in base["depends"].items() if binary in base["linked"].get(owner, []) for item in listed}
    unread = sorted(path for path in edited if os.path.realpath(os.path.join(base["source"], path)) not in read)
    if unread:
        raise Unknown(f"an edit no compile reads: {unread[0]}")
    linked = {item for item, users in base["linked"].items() if binary in users}
    return sorted(item for item, listed in base["depends"].items() if item in linked and wanted & set(listed))


_NAMES = {}


def _named(source, names):
    # Every file under the source tree with one of these base names, as paths from it; a file that could shadow a
    # dependency in an include's search must have its name.
    if source not in _NAMES:
        index = {}
        for directory, folders, files in os.walk(source):
            if directory == source:
                folders[:] = [folder for folder in folders if folder not in NOT_SOURCES]
            for name in files:
                index.setdefault(name, []).append(os.path.relpath(os.path.join(directory, name), source))
        _NAMES[source] = index
    return {name: sorted(_NAMES[source].get(name, [])) for name in sorted(names)}


def _shadows(tokens, base):
    names = {token.rsplit("/", 1)[-1] for token in tokens if token.startswith("<SOURCE>/")}
    return hashlib.sha256(json.dumps(_named(base["source"], names)).encode()).hexdigest()


def record(row, base, originals, binary):
    # A built row's `build` field, after its build: the objects its edit recompiled, each with its command's digest,
    # every dependency its depfile lists now (the edited files by their bytes before the edit, from `originals`, a map
    # of path from the source tree to bytes), the files named as its dependencies; and each edited file's digest.
    edited = edited_files(row)
    recompiled = {}
    for item in recompiled_by(base, edited, binary):
        depfile = os.path.join(base["build"], item + ".d")
        if not os.path.exists(depfile):
            raise Unknown(f"no depfile for {item}")
        if item not in base["commands"]:
            raise Unknown(f"no compile command for {item}")
        depends = {}
        for path in depfile_paths(open(depfile, encoding="utf-8", errors="replace").read()):
            path = os.path.realpath(os.path.normpath(os.path.join(os.path.dirname(depfile), path)))
            token = _token(path, base)
            if token is None:
                continue
            relative = os.path.relpath(path, base["source"]) if token.startswith("<SOURCE>/") else None
            data = originals[relative] if relative in originals else open(path, "rb").read()
            if b"__has_include" in data or b"__has_include" in open(path, "rb").read():
                raise Unknown(f"a dependency that asks __has_include: {token}")
            depends[token] = hashlib.sha256(data).hexdigest()
        recompiled[item] = {"command": base["commands"][item], "depends": depends, "shadows": _shadows(depends, base)}
    return {"recompiled": recompiled, "edited_before": {path: hashlib.sha256(originals[path]).hexdigest() for path in edited}}


def unbuilt(previous, row, base, binary):
    # Whether the row's binary is `previous`'s without building it, judged against the base's snapshot, and if not,
    # why: the first thing that differs, named. The source tree is the base's, no edit applied.
    return unbuilt_over(previous, row, base, binary, ())[:2]


def unbuilt_over(previous, row, base, binary, recorded):
    # `unbuilt`, and the objects that differ by the files of `recorded` alone (paths from the source tree), which a
    # recording of the charges wrote (recorded_only.py): an object the edit recompiles may read one that changed, and
    # any other may differ when its depfile lists one. Every other thing is held as `unbuilt` holds it.
    written = {os.path.realpath(os.path.join(base["source"], path)) for path in recorded}
    over = set()
    stored = (previous or {}).get("build")
    if not stored:
        return False, "an entry with no build record", []
    edited = edited_files(row)
    if sorted(stored["edited_before"]) != edited:
        return False, "the edited files differ", []
    for path in edited:
        full = os.path.join(base["source"], path)
        if not os.path.exists(full) or _sha256(full) != stored["edited_before"][path]:
            return False, f"edited file: {path}", []
    try:
        now = recompiled_by(base, edited, binary)
    except Unknown as why:
        return False, str(why), []
    if now != sorted(stored["recompiled"]):
        grown = sorted(set(now) ^ set(stored["recompiled"]))
        return False, f"recompiled: {len(grown)} differ, first {grown[0]}", []
    for item, held in sorted(stored["recompiled"].items()):
        if base["commands"].get(item) != held["command"]:
            return False, f"compile command: {item}", []
        for token, digest in sorted(held["depends"].items()):
            try:
                path = _untoken(token, base)
            except Unknown as why:
                return False, str(why), []
            if not os.path.exists(path):
                return False, f"dependency missing: {token}", []
            if _sha256(path) != digest:
                if os.path.realpath(path) not in written:
                    return False, f"dependency: {token}", []
                over.add(item)
        if _shadows(held["depends"], base) != held["shadows"]:
            return False, f"a file named as a dependency of {item} added or removed", []
    # The entry's objects are the members the binary loaded (carry.linked_objects, by the linker's map); the base's
    # `linked` is every member of its archives (AQ85, above). So a stored object must be a member the base links, and
    # alike there unless the edit recompiles it; a member the base has that the binary never loaded is no difference
    # (AQ219: compared as equal sets, the skip was dead for every suite but one that loads every member).
    objects = {item for item, users in base["linked"].items() if binary in users}
    missing = sorted(item for item in previous.get("objects", {}) if item not in objects)
    if missing:
        return False, f"the binary's objects differ: {missing[0]} is no member the base links", []
    for item in sorted(previous.get("objects", {})):
        if item not in stored["recompiled"] and base["fingerprints"].get(item) != previous["objects"][item]:
            if not written & set(base["depends"].get(item, ())):
                return False, f"objects: {item}", []
            over.add(item)
    return True, "unbuilt", sorted(over)


def self_test():
    # A tree of two sources and three headers, compiled as CMake's Makefiles build would (an object and its depfile
    # under CMakeFiles/t.dir, a link line, a compile database), its base snapshotted, a row recorded on it; then each
    # change made in a copy and the row judged.
    import shutil
    import tempfile
    failures = []
    directory = tempfile.mkdtemp(prefix="build_skip_self_test_")
    tools = carry.toolchain()
    header = "#pragma once\n#include <stdint.h>\ninline int32_t h(void) { return %d; }\n"
    files = {"src/a.cpp": '#include "inc/h.h"\n#include "inc/third.h"\n// a\nint a(void) { return h() + third(); }\n', "src/b.cpp": '#include "inc/other.h"\nint b(void) { return other(); }\n',
             "inc/h.h": header % 1, "inc/other.h": "#pragma once\ninline int other(void) { return 2; }\n", "inc/third.h": "#pragma once\ninline int third(void) { return 3; }\n"}
    flags = ["-O1", "-std=c++20"]

    def tree(name, changes=(), flags=flags):
        root = os.path.join(directory, name)
        build = os.path.join(root, "build")
        for path, text in list(files.items()) + list(changes):
            os.makedirs(os.path.dirname(os.path.join(root, path)), exist_ok=True)
            open(os.path.join(root, path), "w").write(text)
        target = os.path.join(build, "CMakeFiles", "t.dir")
        os.makedirs(os.path.join(target, "src"), exist_ok=True)
        open(os.path.join(build, "CMakeCache.txt"), "w").write(f"CMAKE_HOME_DIRECTORY:INTERNAL={root}\n")
        database = []
        for source in ("src/a.cpp", "src/b.cpp"):
            # b's target lives in a subdirectory, its database entry's `output` written from the build root, as CMake
            # writes a tests target's.
            where = "" if source == "src/a.cpp" else "sub/"
            output = f"{where}CMakeFiles/t.dir/{source}.o"
            os.makedirs(os.path.join(build, os.path.dirname(output)), exist_ok=True)
            command = ["/usr/bin/c++", *flags, "-I" + root, "-MD", "-MT", output, "-MF", output + ".d", "-o", output, "-c", os.path.join(root, source)]
            subprocess.run(command, cwd=build, check=True, capture_output=True, env=carry.ENVIRONMENT)
            database.append({"directory": os.path.join(build, where) if where else build, "command": " ".join(command), "file": os.path.join(root, source), "output": output})
        json.dump(database, open(os.path.join(build, "compile_commands.json"), "w"))
        # The linker's map flag as CMake's `LINKER:` writes it (AQ85), which carry.link_digest leaves out (AQ87).
        open(os.path.join(target, "link.txt"), "w").write("/usr/bin/c++ CMakeFiles/t.dir/src/a.cpp.o sub/CMakeFiles/t.dir/src/b.cpp.o -Xlinker -map -Xlinker bin/t.map -o bin/t\n")
        _NAMES.clear()
        return root, snapshot(build, tools)

    row = {"key": "T1", "path": "inc/h.h", "old": "return %d", "new": "return %d + 1"}
    root, base = tree("base")
    # AQ419: the base's link digest is carry's, the map's flag left out, so a skipped row's `link` is a built one's.
    line = compare_code.link_line(os.path.join(root, "build"), "t")
    if line is None or base["links"].get("t") != carry.link_digest(line) or carry.link_digest(line) != carry.link_digest(line.replace(" -Xlinker -map -Xlinker bin/t.map", "")):
        failures.append(f"the base's link digest must be carry's, the linker map's flag left out ({base['links'].get('t')})")
    entry = {"objects": {item: base["fingerprints"][item] for item in base["fingerprints"]}}
    entry["build"] = record(row, base, {"inc/h.h": open(os.path.join(root, "inc/h.h"), "rb").read()}, "t")
    if sorted(entry["build"]["recompiled"]) != ["CMakeFiles/t.dir/src/a.cpp.o"]:
        failures.append(f"the edited header's includers were {sorted(entry['build']['recompiled'])}")
    held = entry["build"]["recompiled"].get("CMakeFiles/t.dir/src/a.cpp.o", {}).get("depends", {})
    if sorted(held) != ["<SOURCE>/inc/h.h", "<SOURCE>/inc/third.h", "<SOURCE>/src/a.cpp"]:
        failures.append(f"the dependencies held were {sorted(held)}, the SDK's headers not left out")

    def judged(name, why, changes=(), flags=flags, which=row, previous=None):
        _, again = tree(name, changes, flags)
        result = unbuilt(previous or entry, which, again, "t")
        if result != (why == "unbuilt", why):
            failures.append(f"{name} gave {result}, not {why}")

    judged("unchanged", "unbuilt")
    judged("the edited file changed outside the edit", "edited file: inc/h.h", [("inc/h.h", header % 1 + "inline int more(void) { return 4; }\n")])
    judged("an includer's own source changed", "dependency: <SOURCE>/src/a.cpp", [("src/a.cpp", files["src/a.cpp"].replace("return h()", "return 1 + h()"))])
    judged("a comment in an includer's own source", "dependency: <SOURCE>/src/a.cpp", [("src/a.cpp", files["src/a.cpp"].replace("// a", "// an"))])
    # The auditor's case: a row whose edit is in a source, the header it includes changed under it.
    source_row = {"key": "T2", "path": "src/a.cpp", "old": "return h()", "new": "return 2 + h()"}
    source_entry = {"objects": entry["objects"], "build": record(source_row, base, {"src/a.cpp": open(os.path.join(root, "src/a.cpp"), "rb").read()}, "t")}
    judged("unchanged, an edit in a source", "unbuilt", which=source_row, previous=source_entry)
    judged("a header under the edited file changed", "dependency: <SOURCE>/inc/h.h", [("inc/h.h", header % 9)], which=source_row, previous=source_entry)
    # A row whose edited source's object lives in a subdirectory target, its compile command found though the
    # database's `output` is written from the build root.
    sub_row = {"key": "T3", "path": "src/b.cpp", "old": "return other()", "new": "return 1 + other()"}
    try:
        sub_entry = {"objects": entry["objects"], "build": record(sub_row, base, {"src/b.cpp": open(os.path.join(root, "src/b.cpp"), "rb").read()}, "t")}
        judged("unchanged, an edit in a subdirectory target's source", "unbuilt", which=sub_row, previous=sub_entry)
    except Unknown as why:
        failures.append(f"a subdirectory target's object was not recorded: {why}")
    judged("an unrelated header added", "unbuilt", [("inc/added.h", "#pragma once\n")])
    judged("a file named as a dependency added", "a file named as a dependency of CMakeFiles/t.dir/src/a.cpp.o added or removed", [("src/inc/third.h", "#pragma once\ninline int third(void) { return 5; }\n")])
    judged("a compile flag changed", "compile command: CMakeFiles/t.dir/src/a.cpp.o", flags=["-O2", "-std=c++20"])
    judged("another object's code changed", "objects: sub/CMakeFiles/t.dir/src/b.cpp.o", [("inc/other.h", "#pragma once\ninline int other(void) { return 7; }\n")])
    # AQ424: a header only another object reads (a suite's test header, as tests/vm/cases.h), changed with no code: that
    # object is rebuilt in the base and judged by its code there, so the row stays unbuilt; changed in its code, above.
    judged("a header only another object reads, its code the same", "unbuilt", [("inc/other.h", "#pragma once\n// a comment\ninline int other(void) { return 2; }\ninline int unused(void) { return 9; }\n")])
    judged("another object's lines moved", "unbuilt", [("src/b.cpp", "\n\n" + files["src/b.cpp"])])
    judged("an older entry", "an entry with no build record", previous={"objects": entry["objects"]})
    # A recording's files (recorded_only.py): an object that reads one may differ by it, whether the edit recompiles it
    # or not, and is named; one that reads none may not, nor may the edited file itself.
    def over(name, expected, changes, recorded, which=row, previous=None):
        _, again = tree(name, changes)
        result = unbuilt_over(previous or entry, which, again, "t", recorded)
        if result != expected:
            failures.append(f"{name}, over {recorded}, gave {result}, not {expected}")
    a_object, b_object = "CMakeFiles/t.dir/src/a.cpp.o", "sub/CMakeFiles/t.dir/src/b.cpp.o"
    recorded_header = [("inc/other.h", "#pragma once\ninline int other(void) { return 7; }\n")]
    over("a recorded header another object reads", (True, "unbuilt", [b_object]), recorded_header, ["inc/other.h"])
    over("a header not recorded beside it", (False, f"objects: {b_object}", []), recorded_header, ["inc/third.h"])
    over("a recorded header the recompiled object reads", (True, "unbuilt", [a_object]), [("inc/third.h", "#pragma once\ninline int third(void) { return 8; }\n")], ["inc/third.h"])
    over("the edited file recorded", (False, "edited file: inc/h.h", []), [("inc/h.h", header % 9)], ["inc/h.h"])
    over("nothing recorded changed", (True, "unbuilt", []), [], ["inc/other.h"])
    # AQ219: an entry whose objects are the members the binary loaded, fewer than the base's archives hold, skips; one
    # naming an object the base does not link builds.
    loaded_entry = {"objects": {"CMakeFiles/t.dir/src/a.cpp.o": entry["objects"]["CMakeFiles/t.dir/src/a.cpp.o"]}, "build": entry["build"]}
    judged("the loaded members alone", "unbuilt", previous=loaded_entry)
    stranger = {"objects": dict(entry["objects"], **{"CMakeFiles/t.dir/src/c.cpp.o": "0" * 64}), "build": entry["build"]}
    judged("an object the base never links", "the binary's objects differ: CMakeFiles/t.dir/src/c.cpp.o is no member the base links", previous=stranger)
    # (a): a source that newly includes the edited header, its code unused by the base, so its base object is alike.
    judged("a new includer of the edited header", "recompiled: 1 differ, first sub/CMakeFiles/t.dir/src/b.cpp.o", [("src/b.cpp", '#include "inc/h.h"\n' + files["src/b.cpp"])])
    # (b): a dependency outside both roots and the toolchain's builds.
    _, outside = tree("outside")
    outside["depends"]["CMakeFiles/t.dir/src/a.cpp.o"] = outside["depends"]["CMakeFiles/t.dir/src/a.cpp.o"] + ["/usr/local/include/x.h"]
    try:
        _token("/usr/local/include/x.h", outside)
        failures.append("a dependency in /usr/local was held, not refused")
    except Unknown:
        pass
    if _token(os.path.join(tools["sdk_path"], "usr/include/stdint.h"), base) is not None:
        failures.append("an SDK header was not left out")
    # A dependency asking __has_include, and an edit no compile reads, build.
    asked = {"src/a.cpp": '#include "inc/h.h"\n#if __has_include("inc/maybe.h")\n#endif\nint a(void) { return h(); }\n'}
    asking_root, asking = tree("asking", asked.items())
    try:
        record(row, asking, {"inc/h.h": open(os.path.join(asking_root, "inc/h.h"), "rb").read()}, "t")
        failures.append("a dependency asking __has_include was recorded")
    except Unknown:
        pass
    for path in ("CMakeLists.txt", "docs/language/x.md"):
        try:
            recompiled_by(base, [path], "t")
            failures.append(f"an edit to {path} was taken as compiled")
        except Unknown:
            pass
    escaped = depfile_paths("x.o: a\\ b.h \\\n  c$$d.h\n")
    if escaped != ["a b.h", "c$d.h"]:
        failures.append(f"a depfile's escapes read as {escaped}")
    shutil.rmtree(directory)
    for failure in failures:
        print(f"build_skip self-test: FAILED: {failure}")
    print("build_skip self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 0 if not failures else 1


if __name__ == "__main__" and sys.argv[1:] == ["self-test"]:
    sys.exit(self_test())
