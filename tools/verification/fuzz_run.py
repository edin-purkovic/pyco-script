#!/usr/bin/env python3
# tools/verification/fuzz_run.py: one long fuzz process, on the preset given (`sanitize` for the standing long fuzzes,
# `release` for R3's), with any further arguments passed to the suite (a `--seed=N`), with --case-seconds=0, since a
# long run passes the per-case limit (CLAUDE.md, "Nothing waits on stuck work"): in a session of its own under lldb
# with a time limit, its survivors killed by path, and a timestamped progress log with a heartbeat every five minutes,
# its verdict by lldb's output (processes.lldb_verdict, AQ118), and RUN ENDED last. A process that does not pass keeps
# its whole output in `<log without .log>.output` (AQ153). long_fuzzes.py runs four of them per fuzz.
# Usage: python3 -I tools/verification/fuzz_run.py <preset> <suite> <case> <iterations> <limit seconds> <log> [arg...]
import os, signal, subprocess, sys, time

sys.dont_write_bytecode = True  # no __pycache__ in the tree
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import processes  # noqa: E402

preset, suite, case, iterations, limit, log_path = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5]), sys.argv[6]
extra = sys.argv[7:]
tree = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
binary = os.path.join(tree, f"build/{preset}/bin/pyco-script-{suite}-tests")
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
command = ["perl", "-e", "alarm shift; exec @ARGV", str(limit), "lldb", "--batch", "-o", "process launch -X false", "-k", "bt 8", "-k", "quit", "--", binary, case, f"--iterations={iterations}", "--case-seconds=0"] + extra
started = time.time()
process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace", stdin=subprocess.DEVNULL, start_new_session=True, cwd=tree)
output = []
beat = started
while True:
    try:
        out, _ = process.communicate(timeout=60)
        output.append(out)
        break
    except subprocess.TimeoutExpired:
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
text = "".join(output)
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
