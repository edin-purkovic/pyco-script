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
# Usage: imported by reversions.py and fuzz_run.py; `python3 -I processes.py self-test` prints `processes self-test:
# passed` and exits 0, or names each failure and exits 1.
import os, signal, subprocess, sys, tempfile, time

def kill_group(pid, sent=signal.SIGKILL):
    try:
        os.killpg(pid, sent)
    except (ProcessLookupError, PermissionError):
        pass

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
    finally:
        for name in os.listdir(directory):
            os.remove(os.path.join(directory, name))
        os.rmdir(directory)
    for failure in failures:
        print(f"processes self-test: FAILED: {failure}")
    print("processes self-test: " + ("passed" if not failures else f"{len(failures)} failed"))
    return 1 if failures else 0

if __name__ == "__main__" and sys.argv[1:] == ["self-test"]:
    sys.exit(self_test())
