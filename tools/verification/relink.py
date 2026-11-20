#!/usr/bin/env python3
# tools/verification/relink.py: AQ323's relink assertion for reversions.py. This machine's make (GNU Make 3.81) compares
# times by the second, so a file changed in the second its dependant was built leaves the dependant standing: a row
# built in its tree's last build's second could run a program without its edit (a false miss), or after a restore with
# the row before's (a false catch). The harness waits a second before each row's edits and before each restore; this
# holds, after a row's build, that every program the row runs was linked anew whenever the edit is in a source it links,
# else `BUILD DID NOT RELINK`, never a verdict.
# - An edit links when one of its paths is a C++ source, header or include (.cpp, .h, .inc) outside docs/ and
#   tools/verification/ (the spec's chapters, read at run time, and the harness's own files build nothing).
# - A program is relinked when its file's modification time is past the edit's last write.
# `python3 -I tools/verification/relink.py self-test`: a small program built by make, its source rewritten in the same
# second, and make again, which leaves it standing on this make: `stale` must name it; then, a second later, rewritten
# and built again: `stale` must name nothing. Prints `relink self-test: passed` or what failed.
import os
import shutil
import subprocess
import sys
import tempfile
import time

LINKED = (".cpp", ".h", ".inc")
UNLINKED_ROOTS = ("docs/", "tools/verification/")


def edit_links(paths):
    """Whether an edit of these tree-relative paths reaches a program's objects."""
    return any(path.endswith(LINKED) and not path.startswith(UNLINKED_ROOTS) for path in paths)


def written_at(paths):
    """The latest modification time, in nanoseconds, of the edited files."""
    return max(os.stat(path).st_mtime_ns for path in paths)


def stale(binaries, programs, edited_at):
    """The programs, by name under `binaries`, not linked since `edited_at` (a missing one is stale)."""
    found = []
    for name in programs:
        path = os.path.join(binaries, name)
        if not os.path.exists(path) or os.stat(path).st_mtime_ns <= edited_at:
            found.append(name)
    return found


def _build(directory):
    return subprocess.run(["make", "-s", "-C", directory], capture_output=True, text=True).returncode == 0


def self_test():
    work = tempfile.mkdtemp()
    failed = []
    try:
        source = os.path.join(work, "program.c")
        with open(os.path.join(work, "Makefile"), "w") as written:
            written.write("program: program.c\n\tcc -o program program.c\n")
        open(source, "w").write("int main(void) { return 0; }\n")
        if not _build(work):
            failed.append("the first build failed")
        # Rewritten at once, in the build's second where the clock allows: retried until it lands in that second.
        landed = False
        for _ in range(20):
            built = int(os.stat(os.path.join(work, "program")).st_mtime)
            if int(time.time()) == built:
                open(source, "w").write("int main(void) { return 1; }\n")
                edited = written_at([source])
                landed = int(edited // 1_000_000_000) == built
                break
            open(source, "w").write("int main(void) { return 0; }\n")
            _build(work)
        if landed:
            _build(work)
            if stale(work, ["program"], edited) != ["program"]:
                failed.append("a source rewritten in its program's second, make leaving it standing, was not named stale")
        else:
            failed.append("no rewrite landed in the build's second in 20 tries")
        time.sleep(1.1)
        open(source, "w").write("int main(void) { return 2; }\n")
        edited = written_at([source])
        time.sleep(1.1)
        _build(work)
        if stale(work, ["program"], edited):
            failed.append("a program rebuilt a second past its source's write was named stale")
        if not edit_links(["tests/core/math_tests.cpp"]) or edit_links(["docs/language/21-math.md"]) or edit_links(["tools/verification/gate.py"]):
            failed.append("edit_links named the wrong paths")
    finally:
        shutil.rmtree(work)
    print("relink self-test: " + ("passed" if not failed else "FAILED: " + " | ".join(failed)))
    return not failed


if __name__ == "__main__":
    if sys.argv[1:] == ["self-test"]:
        sys.exit(0 if self_test() else 1)
    print("usage: relink.py self-test")
    sys.exit(2)
