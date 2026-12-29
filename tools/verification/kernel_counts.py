#!/usr/bin/env python3
# tools/verification/kernel_counts.py: what each benchmark kernel does a run, in instructions or in cycles, by one
# commit's release runner beside another's (CLAUDE.md, "Speed is judged by counts", 2026-12-29). It needs no quiet
# machine: a launch's own count of what it retired isn't moved by what else runs, to about 0.02%, and its cycles are
# moved little by their least over launches in turn. So it judges a cut (instructions) and a stage (cycles), and a
# window (window.sh) is left for baselines.
# - Each launch runs one kernel (`--benchmark <kernel>_is_benchmarked`) under lldb with kernel_counts.c put into it,
#   whose first line says what is counted: a launch without that line counts nothing, and is no figure. The runners go
#   in turn, one launch at a time, in one slot of the gate; `launches:N` goes round N times (1; for cycles 4, so the
#   least of 20 measurements).
# - <scratch>/<what>.jsonl keeps a line a launch, so the same command goes on where it was left; it holds the runners'
#   sha256 and refuses another runner under a name it has.
# - It prints each kernel's figure by the first runner named, the base, and every other's over it, with the C++
#   reference beside, which says how much of a difference is the machine's or the allocator's. Past the bound, 1.01 for
#   instructions and 1.05 for cycles, a kernel is named on the last line, and the exit is 1; a kernel with no figure is
#   named too.
# Usage: python3 -I tools/verification/kernel_counts.py <scratch directory> instructions|cycles [launches:N]
#            [kernels:<a,b,...>] <base>=<runner>:<tree> <other>=<runner>:<tree>...
#   each runner a release pyco-script-benchmark-tests, run from its tree's directory, where the kernels' sources are.
#        python3 -I tools/verification/kernel_counts.py self-test
#   on stand-ins for the runners: a kernel past the bound named, one under it not, a launch that counted nothing left
#   without a figure, a second call that launches nothing anew, and another runner under an old name refused.
import hashlib, json, os, re, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True
BOUNDS = {"instructions": 1.01, "cycles": 1.05}
LEVELS = r"(C\+\+ checked|C\+\+ both calls|C\+\+|Pyco Script O0|Pyco Script optimized) [0-9.]+/[0-9.]+ ms \(processor ([0-9.]+)"
SECONDS = 900  # the longest kernel's launch on a busy machine, twice over


def lldb(tree, command, seconds, environment=""):
    given = ["-o", f"settings set target.env-vars {environment}"] if environment else []
    run = ["perl", "-e", "alarm shift; exec @ARGV", str(seconds), "lldb", "--batch", *given, "-o", "process launch -X false", "-k", "bt 6", "-k", "process kill", "-k", "quit", "--", *command]
    text = subprocess.run(run, cwd=tree, stdin=subprocess.DEVNULL, capture_output=True, text=True).stdout.replace("\r", "")
    subprocess.run(["pkill", "-9", "-f", "^" + re.escape(" ".join(command)) + "$"], capture_output=True)
    return text


def figures(text, what, kernel):
    """A launch's counts by level, none where the runner wasn't counted, didn't end right or printed no line."""
    if f"kernel_counts: millions of {what} a run" not in text or "exited with status = 0" not in text:
        return {}
    line = next((line for line in text.split("\n") if f": {kernel}(" in line), "")
    return {level: float(count) for level, count in re.findall(LEVELS, line)}


def judged(lines, what, runners):
    """The table's lines, and the kernels named: past the bound, or with no figure."""
    held = {}
    for each in lines:
        for level, count in each["counts"].items():
            held.setdefault((each["kernel"], level, each["runner"]), []).append(count)
    kernels = list(dict.fromkeys(each["kernel"] for each in lines))
    base, bound, named = runners[0], BOUNDS[what], []
    table = [f"{'kernel':<22}{base:>12}" + "".join(f"{other:>10}" for other in runners[1:]) + "   the C++ reference"]
    for kernel in kernels:
        ours = {name: min(held.get((kernel, "Pyco Script optimized", name), [0])) for name in runners}
        reference = {name: min(held.get((kernel, "C++", name), [0])) for name in runners}
        if not all(ours.values()):
            named.append(f"{kernel} (no figure)")
            table.append(f"{kernel:<22}{'no figure':>12}")
            continue
        over = {name: ours[name] / ours[base] for name in runners[1:]}
        beside = [reference[name] / reference[base] if reference[base] and reference[name] else 0 for name in runners[1:]]
        table.append(f"{kernel:<22}{ours[base]:>12.2f}" + "".join(f"{over[name]:>10.4f}" for name in runners[1:]) + "   " + " ".join(f"{each:.4f}" for each in beside))
        named += [f"{kernel} ({name}/{base} {over[name]:.4f})" for name in runners[1:] if over[name] > bound]
    table.append(f"{len(kernels)} kernels, millions of {what} a run; past {bound} of {base}, or without a figure: {', '.join(named) or 'none'}")
    return table, named


def counted(scratch, what, launches, only, given, launch, kernels):
    """Every launch asked for that <what>.jsonl doesn't have, then the table; the kernels named."""
    os.makedirs(scratch, exist_ok=True)
    path = os.path.join(scratch, what + ".jsonl")
    lines = [json.loads(line) for line in open(path, encoding="utf-8")] if os.path.exists(path) else []
    known = {each["runner"]: each["sha256"] for each in lines}
    shas = {name: hashlib.sha256(open(runner, "rb").read()).hexdigest() for name, (runner, _) in given.items()}
    for name, sha in shas.items():
        if known.get(name, sha) != sha:
            raise SystemExit(f"kernel_counts.py: {name}'s runner is not the one {path} was begun with")
    done = {(each["kernel"], each["runner"], each["launch"]) for each in lines if each["counts"]}
    with open(path, "a", encoding="utf-8") as out:
        for turn in range(launches):
            for kernel in only or kernels:
                for name, (runner, tree) in given.items():
                    if (kernel, name, turn) in done:
                        continue
                    counts = figures(launch(runner, tree, kernel), what, kernel)
                    lines.append({"kernel": kernel, "runner": name, "sha256": shas[name], "launch": turn, "counts": counts})
                    out.write(json.dumps(lines[-1]) + "\n")
                    out.flush()
    table, named = judged([each for each in lines if each["runner"] in given and (not only or each["kernel"] in only)], what, list(given))
    print("\n".join(table))
    return named


def self_test():
    failures = []

    def hold(right, said):
        if not right:
            failures.append(said)

    scratch = tempfile.mkdtemp(prefix="kernel_counts_self_test_")
    for name in ("a", "b"):
        open(os.path.join(scratch, name), "w").write(name)
    planted = {("slower", "b"): 102.0, ("within", "b"): 100.9, ("uncounted", "b"): None}
    launched = []

    def stand_in(runner, tree, kernel):
        name = os.path.basename(runner)
        launched.append((name, kernel))
        count = planted.get((kernel, name), 100.0)
        head = "" if count is None else "kernel_counts: millions of instructions a run\n"
        return head + f"pyco-script-benchmark-tests: {kernel}(1): C++ 1.00/1.00 ms (processor 7.00, 4 a measurement) Pyco Script O0 2.00/2.00 ms (processor 300.00, 1 a measurement) Pyco Script optimized 1.00/1.10 ms (processor {count or 1}, 1 a measurement)\nProcess 1 exited with status = 0 (0x00000000)\n"

    given = {name: (os.path.join(scratch, name), scratch) for name in ("a", "b")}
    kernels = ["even", "slower", "within", "uncounted"]
    named = counted(scratch, "instructions", 1, None, given, stand_in, kernels)
    hold(named == ["slower (b/a 1.0200)", "uncounted (no figure)"], f"the planted kernels must be named and no other: {named}")
    hold(launched == [(name, kernel) for kernel in kernels for name in ("a", "b")], f"each kernel's runners must go in turn: {launched}")
    launched.clear()
    counted(scratch, "instructions", 1, None, given, stand_in, kernels)
    hold(launched == [("b", "uncounted")], f"a second call must launch what has no figure alone: {launched}")
    open(given["b"][0], "w").write("another")
    try:
        counted(scratch, "instructions", 1, None, given, stand_in, kernels)
        hold(False, "another runner under an old name must be refused")
    except SystemExit:
        pass
    shutil.rmtree(scratch)
    for failure in failures:
        print("kernel_counts.py self-test: FAILED: " + failure)
    print(f"kernel_counts.py self-test: {'FAILED' if failures else 'held'}")
    return 1 if failures else 0


def main():
    if sys.argv[1:] == ["self-test"]:
        return self_test()
    if len(sys.argv) < 5 or sys.argv[2] not in BOUNDS:
        raise SystemExit("kernel_counts.py: <scratch directory> instructions|cycles [launches:N] [kernels:<a,b>] <base>=<runner>:<tree> <other>=<runner>:<tree>..., or self-test")
    if sys.platform != "darwin":
        raise SystemExit("kernel_counts.py: the counters it reads are macOS's")
    scratch, what = os.path.abspath(sys.argv[1]), sys.argv[2]
    launches = next((int(each[9:]) for each in sys.argv[3:] if each.startswith("launches:")), 4 if what == "cycles" else 1)
    only = next((each[8:].split(",") for each in sys.argv[3:] if each.startswith("kernels:")), None)
    given = {}
    for each in sys.argv[3:]:
        if "=" in each:
            name, rest = each.split("=", 1)
            given[name] = (os.path.abspath(rest.rsplit(":", 1)[0]), os.path.abspath(rest.rsplit(":", 1)[1]))
    missing = [name for name, (runner, tree) in given.items() if not os.access(runner, os.X_OK) or not os.path.isdir(tree)]
    if len(given) < 2 or missing:
        raise SystemExit(f"kernel_counts.py: a base and another runner are needed{', and there is none at ' + ', '.join(missing) if missing else ''}")
    sys.path.insert(0, HERE)
    import installed_gate

    gate = installed_gate.load()
    os.makedirs(scratch, exist_ok=True)
    library = os.path.join(scratch, "kernel_counts.dylib")
    subprocess.run(["clang", "-O2", "-Wall", "-Wextra", "-Werror", "-dynamiclib", "-o", library, os.path.join(HERE, "kernel_counts.c")], check=True)
    base, tree = next(iter(given.values()))
    claim = gate.acquire(f"the kernels' {what} ({', '.join(given)})", "dev", 2, os.getpid(), lambda line: print(line, flush=True))
    try:
        listed = lldb(tree, [base, "--list"], 60)
        kernels = re.findall(r"^\s*(\w+)_is_benchmarked\s*$", listed, re.M)
        named = counted(scratch, what, launches, only, given, lambda runner, at, kernel: lldb(at, [runner, "--benchmark", "--case-seconds=100000", kernel + "_is_benchmarked"], SECONDS, f"DYLD_INSERT_LIBRARIES={library} PYCO_SCRIPT_COUNT={what}"), kernels)
    finally:
        gate.release(claim)
    return 1 if named else 0


sys.exit(main())
