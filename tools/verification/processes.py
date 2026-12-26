#!/usr/bin/env python3
# tools/verification/processes.py: what the tools do to their own process groups, and the pause a peer's quiet window
# takes (AQ109, 005-03-2d's table):
# - `kill_group(pid, signal)` ends a group its tool started in a session of its own. A group already gone is taken as
#   ended: ProcessLookupError when none of it is left, and PermissionError when only its leader is, an unreaped zombie,
#   which macOS's killpg refuses with EPERM. 03-2d's worker 1 died of that EPERM after a pause by SIGSTOP, whose wall
#   clock ran on and fired its suite's timeout on resume.
# - **The pause file:** while `<scratch directory>/pause` exists, a worker or the table's main starts no row; it waits
#   at the row's boundary, said once with the time it waited when it goes on. Nothing running is stopped, so no time
#   limit runs on through a pause: a quiet window is `touch <scratch>/pause`, its end `rm <scratch>/pause`, and the row
#   in flight ends first. Never SIGSTOP (CLAUDE.md, the user's amendment of 2026-11-03).
# - `lldb_verdict(text, name)`: a run's verdict from its output under lldb, `passed` or `FAILED (...)`, by
#   lldb_verdict.sh's one rule (AQ118): an exit of status 0 that lldb printed, nothing stopped, and `name`'s summary.
# Usage: imported by reversions.py, fuzz_run.py, long_fuzzes.py and pass2_alone.py; `python3 -I processes.py self-test`
# prints `processes self-test: passed` and exits 0, or names each failure and exits 1.
import os, signal, subprocess, sys, tempfile, time

def kill_group(pid, sent=signal.SIGKILL):
    try:
        os.killpg(pid, sent)
    except (ProcessLookupError, PermissionError):
        pass

HERE = os.path.dirname(os.path.abspath(__file__))

# The text written to a file of its own, for lldb_verdict.sh to read, which holds the rule, so the tools and the shell
# drivers judge a run alike.
def lldb_verdict(text, name):
    with tempfile.NamedTemporaryFile("w", suffix=".log", delete=False) as log:
        log.write(text)
    try:
        judged = subprocess.run(["bash", "-c", 'source "$0" && lldb_verdict "$1" "$2"', os.path.join(HERE, "lldb_verdict.sh"), log.name, name], capture_output=True, text=True)
        return judged.stdout.strip() or f"FAILED (lldb_verdict.sh gave nothing: {judged.stderr.strip()[:200]})"
    finally:
        os.remove(log.name)

def paused(scratch_directory):
    return os.path.exists(os.path.join(scratch_directory, "pause"))

# Waits while the pause file is there, saying so once when it begins and once when it ends; returns the seconds waited.
def wait_while_paused(scratch_directory, say, sleep=time.sleep, poll=10):
    waited = 0
    if paused(scratch_directory):
        say("paused at a row's boundary: the pause file is there")
        while paused(scratch_directory):
            sleep(poll)
            waited += poll
        say(f"goes on: the pause file is gone, after {waited} s")
    return waited

# A claim made only while the pause file is not there: the pause waited out, then the claim, which may wait at the gate
# for a long time, and the pause read again once it is granted. A claim granted while the pause file is there is given
# back and the pause waited out again. (006-04-2: a long fuzz process passed the pause at 17:00, waited in the gate's
# queue, and started at 17:36, 32 minutes into the pause written at 17:04.)
def claim_unpaused(scratch_directory, say, claim, give_back, sleep=time.sleep, poll=10):
    while True:
        wait_while_paused(scratch_directory, say, sleep=sleep, poll=poll)
        held = claim()
        if not paused(scratch_directory):
            return held
        give_back(held)
        say("the pause file came while it waited at the gate: its claim given back")

def self_test():
    failures = []
    # A live group is ended.
    sleeper = subprocess.Popen(["sleep", "30"], start_new_session=True)
    kill_group(sleeper.pid)
    if sleeper.wait(timeout=10) != -signal.SIGKILL:
        failures.append(f"a live group must end by SIGKILL, not {sleeper.returncode}")
    # A group whose leader is an unreaped zombie: killpg's EPERM on macOS, taken as ended.
    zombie = subprocess.Popen(["true"], start_new_session=True)
    time.sleep(0.5)
    try:
        kill_group(zombie.pid)
    except OSError as error:
        failures.append(f"a group whose leader is a zombie must be taken as ended, not {type(error).__name__}")
    zombie.wait()
    # A group gone whole, its leader reaped: ProcessLookupError, taken as ended.
    try:
        kill_group(zombie.pid)
    except OSError as error:
        failures.append(f"a group gone whole must be taken as ended, not {type(error).__name__}")
    directory = tempfile.mkdtemp(prefix="processes_self_test_")
    try:
        said = []
        if wait_while_paused(directory, said.append, sleep=lambda seconds: None) != 0 or said:
            failures.append(f"with no pause file nothing waits or is said: {said}")
        open(os.path.join(directory, "pause"), "w").close()
        # The window ends after two polls: the second sleep removes the file.
        polls = []
        def sleeping(seconds):
            polls.append(seconds)
            if len(polls) == 2:
                os.remove(os.path.join(directory, "pause"))
        waited = wait_while_paused(directory, said.append, sleep=sleeping, poll=10)
        if waited != 20 or len(said) != 2 or not said[0].startswith("paused") or "after 20 s" not in said[1]:
            failures.append(f"a pause of two polls waits 20 s and says its start and end: {waited}, {said}")
        # A pause written while the claim waits at the gate: the claim is given back, the pause waited out, and the
        # second claim, made with no pause file, is the one returned.
        made, given = [], []
        def claiming():
            made.append(len(made))
            if len(made) == 1:
                open(os.path.join(directory, "pause"), "w").close()
            return made[-1]
        def clearing(seconds):
            os.remove(os.path.join(directory, "pause"))
        said.clear()
        held = claim_unpaused(directory, said.append, claiming, given.append, sleep=clearing, poll=10)
        if held != 1 or given != [0] or len(made) != 2 or not any("given back" in line for line in said):
            failures.append(f"a claim granted while paused is given back and made again after the pause: {held}, {given}, {made}, {said}")
        # With no pause, the one claim is returned at once.
        made.clear()
        given.clear()
        held = claim_unpaused(directory, said.append, lambda: made.append(7) or 7, given.append, sleep=lambda seconds: None)
        if held != 7 or given or made != [7]:
            failures.append(f"with no pause the one claim is returned: {held}, {given}, {made}")
    finally:
        for name in os.listdir(directory):
            os.remove(os.path.join(directory, name))
        os.rmdir(directory)
    # lldb_verdict on runs planted under lldb: a pass, a trap, a failing exit and a run with no summary.
    planted = tempfile.mkdtemp(prefix="processes_verdict_")
    try:
        for name, body, expected in (("passing", 'printf("passing: 1 cases, 1 checks, 0 failed\\n"); return 0;', "passed"),
                                     ("trapping", 'printf("trapping: 1 cases, 1 checks, 0 failed\\n"); __builtin_trap();', "FAILED"),
                                     ("failing", 'printf("failing: 1 cases, 1 checks, 1 failed\\n"); return 1;', "FAILED"), ("unsummed", "return 0;", "FAILED")):
            source = os.path.join(planted, name + ".c")
            open(source, "w").write("#include <stdio.h>\nint main(void) { " + body + " }\n")
            binary = os.path.join(planted, name)
            if subprocess.run(["cc", "-o", binary, source], capture_output=True).returncode != 0:
                failures.append(f"the planted {name} did not build")
                continue
            ran = subprocess.run(["perl", "-e", "setpgrp(0,0); alarm 60; exec @ARGV", "lldb", "--batch", "-o", "run", "-k", "bt 6", "-k", "process kill", "-k", "quit", "--", binary], stdin=subprocess.DEVNULL, capture_output=True, text=True)
            subprocess.run(["pkill", "-9", "-f", f"^{binary}( |$)"])
            judged = lldb_verdict(ran.stdout + ran.stderr, name)
            if judged.split(" ")[0] != expected:
                failures.append(f"the planted {name} was judged {judged}, not {expected}")
    finally:
        for name in os.listdir(planted):
            os.remove(os.path.join(planted, name))
        os.rmdir(planted)
    for failure in failures:
        print(f"processes self-test: FAILED: {failure}")
    print("processes self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 1 if failures else 0

if __name__ == "__main__" and sys.argv[1:] == ["self-test"]:
    sys.exit(self_test())
