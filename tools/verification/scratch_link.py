#!/usr/bin/env python3
# tools/verification/scratch_link.py: a suite linked by hand from a finished build's objects, a few of them compiled
# anew, writing no file under the tree the build stands in (the auditor's ruling at 006/05-3, after four scratch links
# had each written their link map over the build's own, since a link line names its map by a whole path).
# - `linked` takes the build directory, the program's name, and the folder the program, its map and its copies of the
#   libraries go in. `objects` gives a source of the program its new object, and `members` a source of a library the
#   line takes, Pyco Script's or the test runner's, its new object, put in that library's copy. Each is named by its
#   path in the tree, and one the link line or its libraries do not hold exactly once is refused. `library` is another
#   archive to stand in the library's place.
# - The line is read against a list of what a link line of this repository holds. `-o` and every form of `-map` go to
#   the folder, every input is written by its whole path, and the link runs in the folder. Any other option is refused,
#   since it may name a file to write, and so is a folder inside the tree, by its real path.
# `python3 -I tools/verification/scratch_link.py <build directory> <program> <folder> [<source>=<object>...]`, where a
# source under pyco-script/ or tests/test/ is a library's; `... scratch_link.py self-test`: small programs linked from a planted
# build, its files compared before and after, and each way to write in it refused.
import hashlib
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile

LIBRARY = "libpyco_script.a"
PLAIN = re.compile(r"-g|-O[0-3s]|-D\w+(=\w*)?|-fsanitize=[a-z,]+|-fprofile-instr-generate")
VALUED = ("-arch", "-isysroot")
LINKER = ("-search_paths_first", "-headerpad_max_install_names", "-dead_strip")
INPUTS = (".o", ".a", ".dylib", ".tbd")


class refused_t(Exception):
    """A link this tool does not run, and why."""


def _within(path, root):
    path, root = os.path.realpath(path), os.path.realpath(root)
    return path == root or path.startswith(root + os.sep)


def _build_holding(folder):
    """The nearest build directory above `folder`, and the tree it was made from, by its cache."""
    while not os.path.exists(os.path.join(folder, "CMakeCache.txt")):
        if folder == os.path.dirname(folder):
            raise refused_t("no CMakeCache.txt stands above the link line")
        folder = os.path.dirname(folder)
    for line in open(os.path.join(folder, "CMakeCache.txt")):
        if line.startswith("CMAKE_HOME_DIRECTORY:INTERNAL="):
            return folder, line.split("=", 1)[1].strip()
    raise refused_t(f"{folder}/CMakeCache.txt names no source tree")


def _streams(words):
    """The words after the compiler as (whether the linker's own, word), `-Wl,` and `-Xlinker` read as one stream."""
    read, at = [], 0
    while at < len(words):
        if words[at].startswith("-Wl,"):
            read.extend((True, word) for word in words[at][4:].split(","))
        elif words[at] == "-Xlinker":
            at += 1
            if at == len(words):
                raise refused_t("the line ends at -Xlinker")
            read.append((True, words[at]))
        else:
            read.append((False, words[at]))
        at += 1
    return read


def rewritten(line, directory, program, folder):
    """The link line's words with everything it writes in `folder`, or refused_t."""
    words = shlex.split(line)
    read, out, named, at = _streams(words[1:]), [words[0]], 0, 0

    def value(linker):
        if at + 1 == len(read) or read[at + 1][0] != linker:
            raise refused_t(f"{read[at][1]} is given no value")
        return read[at + 1][1]

    while at < len(read):
        linker, word = read[at]
        if linker and word == "-map":
            value(True)
            out += ["-Xlinker", "-map", "-Xlinker", os.path.join(folder, program + ".map")]
            at += 1
        elif linker and word in LINKER:
            out += ["-Xlinker", word]
        elif not linker and word == "-o":
            value(False)
            named += 1
            out += ["-o", os.path.join(folder, program)]
            at += 1
        elif not linker and word in VALUED:
            out += [word, value(False)]
            at += 1
        elif not linker and PLAIN.fullmatch(word):
            out.append(word)
        elif not linker and not word.startswith(("-", "@")) and word.endswith(INPUTS):
            path = os.path.normpath(os.path.join(directory, word))
            if not os.path.isfile(path):
                raise refused_t(f"no file stands at the input {word}")
            out.append(path)
        else:
            raise refused_t(f"{word} is not known here, and may name a file to write")
        at += 1
    if named != 1:
        raise refused_t(f"the line names its program {named} times")
    return out


def linked(build, program, folder, objects=None, members=None, library=None):
    """Links `program` in `folder` from the objects of `build`, and gives its path."""
    build = os.path.realpath(build)
    lines = [os.path.join(at, "link.txt") for at, _, files in os.walk(build)
             if os.path.basename(at) == program + ".dir" and "link.txt" in files]
    if len(lines) != 1:
        raise refused_t(f"{len(lines)} link lines of {program} stand under {build}")
    home, tree = _build_holding(os.path.dirname(lines[0]))
    os.makedirs(folder, exist_ok=True)
    folder = os.path.realpath(folder)
    for root in (home, tree):
        if _within(folder, root):
            raise refused_t(f"{folder} is inside {root}, the tree the link line came from")
    for name in os.listdir(folder):
        if os.path.islink(os.path.join(folder, name)):
            raise refused_t(f"{folder}/{name} is a link to another file")
    text = [line for line in open(lines[0]).read().splitlines() if line.strip()]
    if len(text) != 1:
        raise refused_t(f"{lines[0]} holds {len(text)} commands")
    own = os.path.dirname(lines[0])  # <directory>/CMakeFiles/<program>.dir
    directory = os.path.dirname(os.path.dirname(own))
    words = rewritten(text[0], directory, program, folder)
    beside = os.path.join(tree, os.path.relpath(directory, home))
    for source, made in (objects or {}).items():
        under = os.path.relpath(os.path.join(tree, source), beside).replace("../", "__/")  # as CMake names it
        path = os.path.join(own, under + ".o")
        if words.count(path) != 1:
            raise refused_t(f"the line holds the object of {source} {words.count(path)} times")
        words[words.index(path)] = os.path.abspath(made)
    if members or library:
        archives = [word for word in dict.fromkeys(words) if word.endswith(".a") and _within(word, home)]
        its_own = [word for word in archives if os.path.basename(word) == LIBRARY]
        if len(its_own) != 1:
            raise refused_t(f"the line holds {len(its_own)} libraries named {LIBRARY}")
        given = {word: library if library and word == its_own[0] else word for word in archives}
        held = {word: subprocess.run(["ar", "t", given[word]], check=True, capture_output=True,
                                     text=True).stdout.split() for word in archives}
        changed = {its_own[0]: []}
        for source, made in (members or {}).items():
            member = os.path.basename(source) + ".o"
            holders = [word for word in archives for name in held[word] if name == member]
            if len(holders) != 1:
                raise refused_t(f"the line's libraries hold {member} {len(holders)} times")
            changed.setdefault(holders[0], []).append((member, made))
        for its, put in changed.items():
            copy = os.path.join(folder, os.path.basename(its))
            shutil.copyfile(given[its], copy)
            for member, made in put:
                new = os.path.join(folder, member)
                if os.path.abspath(made) != new:
                    shutil.copyfile(made, new)
                subprocess.run(["ar", "r", copy, new], check=True, capture_output=True)
            subprocess.run(["ranlib", copy], check=True)
            words = [copy if word == its else word for word in words]
    ran = subprocess.run(words, cwd=folder, capture_output=True, text=True)
    if ran.returncode != 0:
        raise refused_t("the link failed: " + ran.stderr[:3000])
    return os.path.join(folder, program)


def _listing(root):
    held = {}
    for at, folders, files in os.walk(root):
        held[at] = (os.stat(at).st_mtime_ns, sorted(folders))
        for name in files:
            path = os.path.join(at, name)
            held[path] = (os.stat(path).st_mtime_ns, hashlib.sha256(open(path, "rb").read()).hexdigest())
    return held


def _symbols(path):
    return subprocess.run(["nm", path], check=True, capture_output=True, text=True).stdout


def self_test():
    work = os.path.realpath(tempfile.mkdtemp())
    failed = []
    try:
        tree, scratch = os.path.join(work, "tree"), os.path.join(work, "scratch")
        home = os.path.join(tree, "build", "debug")
        own = os.path.join(home, "tests", "CMakeFiles", "suite.dir")
        for path in (os.path.join(own, "vm"), os.path.join(own, "__"), os.path.join(home, "lib"),
                     os.path.join(home, "bin"), scratch):
            os.makedirs(path)
        open(os.path.join(home, "CMakeCache.txt"), "w").write(f"CMAKE_HOME_DIRECTORY:INTERNAL={tree}\n")

        def compiled(text, path):
            subprocess.run(["cc", "-c", "-x", "c", "-", "-o", path], input=text, text=True, check=True)

        compiled("int inner(void); int main(void) { return inner(); }\n", os.path.join(own, "vm", "run.cpp.o"))
        compiled("int inner(void) { return 0; }\n", os.path.join(home, "lib", "inner.cpp.o"))
        subprocess.run(["ar", "rc", os.path.join(home, "lib", LIBRARY), os.path.join(home, "lib", "inner.cpp.o")],
                       check=True)
        runner, twice = os.path.join(home, "lib", "librunner.a"), os.path.join(home, "lib", "libtwice.a")
        compiled("int runner(void) { return 0; }\n", os.path.join(home, "lib", "test.cpp.o"))
        subprocess.run(["ar", "rc", runner, os.path.join(home, "lib", "test.cpp.o")], check=True)
        subprocess.run(["ar", "rc", twice, os.path.join(home, "lib", "inner.cpp.o")], check=True)
        its_map = os.path.join(home, "bin", "suite.map")
        open(its_map, "w").write("the build's own map\n")
        new_main, new_inner = os.path.join(scratch, "main.o"), os.path.join(scratch, "new.o")
        compiled("int inner(void); int new_main(void) { return 1; } int main(void) { return new_main() + inner(); }\n",
                 new_main)
        compiled("int new_inner(void) { return 1; } int inner(void) { return new_inner(); }\n", new_inner)
        body = f'"CMakeFiles/suite.dir/vm/run.cpp.o" -o ../bin/suite ../lib/{LIBRARY}'
        maps = {"-Xlinker twice": f"-Xlinker -map -Xlinker {its_map}", "one -Wl": f"-Wl,-map,{its_map}",
                "two of -Wl": f"-Wl,-map -Wl,{its_map}", "one of each": f"-Wl,-map -Xlinker {its_map}",
                "a path from the directory": "-Wl,-search_paths_first,-map,../bin/suite.map", "no map": ""}
        number = 0

        def tried(line, objects=None, members=None, folder=None, library=None):
            nonlocal number
            number += 1
            open(os.path.join(own, "link.txt"), "w").write(line + "\n")
            before = _listing(tree)
            try:
                said = linked(home, "suite", folder or os.path.join(scratch, str(number)), objects, members, library)
            except refused_t as why:
                said = why
            if _listing(tree) != before:
                failed.append(f"the tree was written to by: {line}")
            return said

        for label, given in maps.items():
            said = tried(f"/usr/bin/cc -g {given} {body}", {"tests/vm/run.cpp": new_main},
                         {"pyco-script/src/inner.cpp": new_inner})
            if isinstance(said, refused_t):
                failed.append(f"{label}: refused, {said}")
            elif "_new_main" not in _symbols(said) or "_new_inner" not in _symbols(said):
                failed.append(f"{label}: the program does not hold the new objects")
            elif os.path.exists(said + ".map") != (given != ""):
                failed.append(f"{label}: the folder's map is wrong")
        shutil.copyfile(os.path.join(own, "vm", "run.cpp.o"), os.path.join(own, "__", "tool.cpp.o"))
        said = tried(f"/usr/bin/cc CMakeFiles/suite.dir/__/tool.cpp.o -o ../bin/suite ../lib/{LIBRARY}",
                     {"tool.cpp": new_main})
        if isinstance(said, refused_t) or "_new_main" not in _symbols(said):
            failed.append(f"a source beside the program's folder is not replaced: {said}")
        calls, new_runner = os.path.join(scratch, "calls.o"), os.path.join(scratch, "runner.o")
        compiled("int inner(void); int runner(void); int main(void) { return inner() + runner(); }\n", calls)
        compiled("int new_runner(void) { return 1; } int runner(void) { return new_runner(); }\n", new_runner)
        said = tried(f"/usr/bin/cc {body} ../lib/librunner.a", {"tests/vm/run.cpp": calls},
                     {"tests/test/test.cpp": new_runner, "pyco-script/src/inner.cpp": new_inner})
        if isinstance(said, refused_t) or "_new_runner" not in _symbols(said) or "_new_inner" not in _symbols(said):
            failed.append(f"a source of a second library is not replaced beside the first's: {said}")
        said = tried(f"/usr/bin/cc {body}")
        if isinstance(said, refused_t) or "_new_main" in _symbols(said) or "_new_inner" in _symbols(said):
            failed.append("a link with nothing replaced is not the build's own program")
        other = os.path.join(scratch, "other.a")
        subprocess.run(["ar", "rc", other, new_inner], check=True)
        said = tried(f"/usr/bin/cc {body}", library=other)
        if isinstance(said, refused_t) or "_new_inner" not in _symbols(said):
            failed.append(f"another library does not stand in the build's place: {said}")
        within = os.path.join(scratch, "within")
        os.symlink(os.path.join(home, "bin"), within)
        planted = os.path.join(scratch, "planted")
        os.makedirs(planted)
        os.symlink(its_map, os.path.join(planted, "suite.map"))
        refusals = {
            "a linker's option that writes": (f"/usr/bin/cc -Wl,-dependency_info,{home}/bin/d {body}", {}),
            "the driver's option that writes": (f"/usr/bin/cc -save-temps {body}", {}),
            "another spelling of a map": (f"/usr/bin/cc -Wl,-Map={its_map} {body}", {}),
            "a profile's path": (f"/usr/bin/cc -fprofile-instr-generate={home}/bin/p {body}", {}),
            "a response file": (f"/usr/bin/cc @{home}/bin/r {body}", {}),
            "a map with no path": (f"/usr/bin/cc {body} -Wl,-map", {}),
            "a file that is no input": (f"/usr/bin/cc {body} {its_map}", {}),
            "an input that does not stand": (f"/usr/bin/cc {body} ../lib/none.a", {}),
            "no program": ("/usr/bin/cc CMakeFiles/suite.dir/vm/run.cpp.o", {}),
            "two programs": (f"/usr/bin/cc {body} -o ../bin/other", {}),
            "two commands": (f"/usr/bin/cc {body}\n/usr/bin/cc {body}", {}),
            "a source the line does not hold": (f"/usr/bin/cc {body}", {"objects": {"tests/vm/other.cpp": new_main}}),
            "a source the library does not hold": (f"/usr/bin/cc {body}", {"members": {"no.cpp": new_inner}}),
            "a source two libraries hold": (f"/usr/bin/cc {body} ../lib/libtwice.a",
                                            {"members": {"inner.cpp": new_inner}}),
            "a folder in the tree": (f"/usr/bin/cc {body}", {"folder": os.path.join(home, "bin")}),
            "a folder that leads into the tree": (f"/usr/bin/cc {body}", {"folder": within}),
            "a map that leads into the tree": (f"/usr/bin/cc {maps['one -Wl']} {body}", {"folder": planted}),
        }
        for label, (line, given) in refusals.items():
            if not isinstance(tried(line, **given), refused_t):
                failed.append(f"{label}: not refused")
        said = "passed" if not failed else "FAILED: " + " | ".join(failed)
        print(f"scratch_link self-test: {number} links and refusals, {said}")
    finally:
        shutil.rmtree(work)
    return not failed


def main(words):
    if words == ["self-test"]:
        return 0 if self_test() else 1
    if len(words) < 3 or any("=" not in word for word in words[3:]):
        print("usage: scratch_link.py <build directory> <program> <folder> [<source>=<object>...] | self-test")
        return 2
    objects, members = {}, {}
    for word in words[3:]:
        source, made = word.split("=", 1)
        (members if source.startswith(("pyco-script/", "tests/test/")) else objects)[source] = made
    try:
        print(linked(words[0], words[1], words[2], objects, members))
    except refused_t as why:
        print(f"REFUSED: {why}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
