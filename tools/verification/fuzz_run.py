#!/usr/bin/env python3
# tools/verification/fuzz_run.py: one long fuzz process, on the preset given (`sanitize` for the standing long fuzzes,
# `release` for R3's), with any further arguments passed to the suite (a `--seed=N`), with --case-seconds=0, since a
# long run passes the per-case limit (CLAUDE.md, "Nothing waits on stuck work"): in a session of its own under lldb
# with a time limit, its survivors killed by path, and a timestamped progress log with a heartbeat every five minutes,
# its verdict by lldb's output (processes.lldb_verdict, AQ118), and RUN ENDED last. A process that does not pass keeps
# its whole output in `<log without .log>.output` (AQ153). long_fuzzes.py runs four of them per fuzz.
# The hold now (gate.py, AQ305): when the gate's hold has its end mark, the run's group and its binary's processes are
# ended within seconds, its log says so, no verdict is given, and it exits ENDED_AT_THE_HOLD, for its driver to rerun it
# whole with the same seed once the hold is lifted. A process of no driver's (`--self-test`) proves that path on a
# planted binary.
# Usage: python3 -I tools/verification/fuzz_run.py <preset> <suite> <case> <iterations> <limit seconds> <log> [arg...]
import os, signal, subprocess, sys, time

sys.dont_write_bytecode = True  # no __pycache__ in the tree
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import installed_gate  # noqa: E402
gate = installed_gate.load()  # the installed gate (AQ338), else this tree's
import processes  # noqa: E402
import shutil  # noqa: E402

ENDED_AT_THE_HOLD = 3
# How often the run looks for the hold's end mark, in seconds; its output is read at the same pace.
POLL_SECONDS = 5

if sys.argv[1:] == ["--self-test"]:
    # A planted tree: these tools beside a binary that sleeps, run as a release spec suite under a gate of its own; the
    # hold now set two seconds in. It must end at once with ENDED_AT_THE_HOLD, say so, give no verdict, and leave no
    # process of the binary or of its copy; its limits line written, the copy removed.
    import shutil, tempfile
    here = os.path.dirname(os.path.abspath(__file__))
    work = tempfile.mkdtemp(prefix="fuzz_run_self_test_")
    tools = os.path.join(work, "tools", "verification")
    os.makedirs(tools)
    for name in ("fuzz_run.py", "gate.py", "installed_gate.py", "processes.py", "lldb_verdict.sh"):
        shutil.copy(os.path.join(here, name), tools)
    os.makedirs(os.path.join(work, "build", "release", "bin"))
    planted = os.path.join(work, "build", "release", "bin", "pyco-script-spec-tests")
    open(planted + ".c", "w").write("#include <unistd.h>\nint main(void) { sleep(120); return 0; }\n")
    failures = []
    if subprocess.run(["cc", "-o", planted, planted + ".c"], capture_output=True).returncode != 0:
        failures.append("the planted binary did not build")
    else:
        environment = dict(os.environ, PYCO_SCRIPT_GATE=os.path.join(work, "gate"))
        log_path = os.path.join(work, "run.log")
        began = time.time()
        run = subprocess.Popen([sys.executable, "-I", os.path.join(tools, "fuzz_run.py"), "release", "spec", "planted_case", "10", "600", log_path, "--seed=7"], env=environment, stdin=subprocess.DEVNULL)
        time.sleep(2)
        subprocess.run([sys.executable, "-I", os.path.join(tools, "gate.py"), "hold", "now"], env=environment, check=True)
        status = run.wait(timeout=120)
        text = open(log_path).read()
        if status != ENDED_AT_THE_HOLD:
            failures.append(f"it exited {status}, not {ENDED_AT_THE_HOLD}")
        if text.count("ended at the hold") != 1:
            failures.append("its log must say once that it ended at the hold")
        if "lldb's verdict" in text:
            failures.append("an ended run must give no verdict")
        if time.time() - began > 30:
            failures.append(f"it took {time.time() - began:.0f} s to end, not seconds")
        own = os.path.join(work, "run.bin")
        for path in (planted, own):
            if subprocess.run(["pgrep", "-f", path], capture_output=True).returncode == 0:
                failures.append(f"a process of {path} was left")
                subprocess.run(["pkill", "-9", "-f", path])
        # The watchdog's limit by process: its alarm and its own copy's directory, a line as it started, and the copy
        # gone once it ended.
        limits = open(os.path.join(work, "limits.txt")).read() if os.path.exists(os.path.join(work, "limits.txt")) else ""
        if limits != f"600 {own}\n":
            failures.append(f"its limits line must be its alarm and its own copy's directory: {limits!r}")
        if os.path.exists(own):
            failures.append("its binary's copy must be removed once it has ended")
    shutil.rmtree(work, ignore_errors=True)
    for failure in failures:
        print(f"fuzz_run self-test: FAILED: {failure}")
    print("fuzz_run self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    sys.exit(1 if failures else 0)

preset, suite, case, iterations, limit, log_path = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5]), sys.argv[6]
extra = sys.argv[7:]
tree = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# The watchdog's limit by process (005/11 R13): the process runs a copy of its binary in a directory of its own beside
# its log, so its command names a path no other process's does, and that directory with the run's own alarm goes into
# the log directory's limits.txt as it starts (`SECONDS PATH`), for audit/watchdog.sh --limits to judge it by its own
# limit. The copy keeps the binary's name, which the suite's lines carry, and is removed once the run has ended.
built = os.path.join(tree, f"build/{preset}/bin/pyco-script-{suite}-tests")
own = (log_path[:-4] if log_path.endswith(".log") else log_path) + ".bin"
shutil.rmtree(own, ignore_errors=True)
os.makedirs(own)
binary = os.path.join(own, os.path.basename(built))
shutil.copy2(built, binary)
with open(os.path.join(os.path.dirname(os.path.abspath(log_path)), "limits.txt"), "a") as limits:
    limits.write(f"{limit} {own}\n")
log = open(log_path, "w")

def say(line):
    log.write(time.strftime("%Y-%m-%d %H:%M:%S ") + line + "\n")
    log.flush()

# Its own processes alone, by the binary and its whole command line, so runs of one binary side by side, each on its
# own seed, never reap each other.
def reap():
    found = subprocess.run(["pgrep", "-f", " ".join([binary, case, f"--iterations={iterations}", "--case-seconds=0"] + extra)], capture_output=True, text=True).stdout.split()
    for pid in found:
        try:
            os.kill(int(pid), signal.SIGKILL)
        except ProcessLookupError:
            pass
    return len(found)

say(f"RUN BEGINS: {case} --iterations={iterations} on {preset}, limit {limit} s, --case-seconds=0" + "".join(" " + argument for argument in extra))
command = ["perl", "-e", "alarm shift; exec @ARGV", str(limit), "lldb", "--batch", "-o", "process launch -X false", "-k", "bt 8", "-k", "process kill", "-k", "quit", "--", binary, case, f"--iterations={iterations}", "--case-seconds=0"] + extra
started = time.time()
process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", stdin=subprocess.DEVNULL, start_new_session=True, cwd=tree)
output = []
beat = started
ended_at_the_hold = False
while True:
    try:
        out, _ = process.communicate(timeout=POLL_SECONDS)
        output.append(out)
        break
    except subprocess.TimeoutExpired:
        if gate.hold_ends():
            processes.kill_group(process.pid, signal.SIGKILL)
            out, _ = process.communicate()
            output.append(out)
            ended_at_the_hold = True
            break
        if time.time() - started > limit + 60:
            processes.kill_group(process.pid, signal.SIGKILL)
            out, _ = process.communicate()
            output.append(out)
            say("past its limit: its group killed")
            break
        if time.time() - beat >= 300:
            beat = time.time()
            say(f"running, {time.time() - started:.0f} s")
killed = reap()
shutil.rmtree(own, ignore_errors=True)
text = "".join(output)
if ended_at_the_hold:
    say(f"ended at the hold (gate.py hold now, AQ305) after {time.time() - started:.0f} s, {killed} process(es) of the binary ended: no verdict; its driver reruns it whole with the same seed")
    say(f"RUN ENDED: {case} at the hold")
    sys.exit(ENDED_AT_THE_HOLD)
for line in text.split("\n"):
    # The suite's lines, and a fuzz's own failure lines ("the API fuzz, seed N, iteration M: ..."), which part 4's API
    # failure showed this filter dropping; and the coverage-guided engine's ("pyco-script-fuzzer: ..."), its end line
    # the inputs a run ran, which 10-3-2's release runs showed it dropping.
    if line.startswith(f"pyco-script-{suite}-tests:") or line.startswith("pyco-script-fuzzer:") or (line.startswith("the ") and ", seed " in line) or line.startswith("FAIL") or "stop reason" in line or "PYCO_SCRIPT_ASSERT" in line or "runtime error" in line or "ERROR: AddressSanitizer" in line or "exited with status" in line:
        say(line.strip())
if killed:
    say(f"{killed} process(es) of the binary left behind, killed")
verdict = processes.lldb_verdict(text, f'pyco-script-{suite}-tests')
# A process that did not pass keeps its whole output beside its log, so what a failing case prints (the program a
# checker fuzz mutated, a backtrace past the lines above) is never lost to a rerun (AQ153: the checker's fuzz's
# program and the generator's assert's backtrace were).
if verdict != "passed":
    whole = log_path[:-4] + ".output" if log_path.endswith(".log") else log_path + ".output"
    open(whole, "w", encoding="utf-8", errors="replace").write(text)
    say(f"its whole output: {whole}")
say(f"lldb's verdict: {verdict}")
say(f"RUN ENDED: {case} after {time.time() - started:.0f} s")
