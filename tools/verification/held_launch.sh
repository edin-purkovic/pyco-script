#!/bin/bash
# tools/verification/held_launch.sh: one launch of a timing run under lldb whose start is held (AQ352, 005/11). lldb's
# `process launch` sometimes never starts the program: twice in r12's timing run (local 2, base 3, 2026-11-20) its output
# ended at the launch command, with no line of debugserver's and none of the program's, until the 300 s alarm. In batch
# mode lldb prints its "Process N launched" line only when the program stops, so the start is seen by a process of the
# program's path. The bound, START_SECONDS, is about 34 times the slowest start seen (0.29 s of ten launches of a
# release runner beside one long fuzz process, r12/start, 2026-11-20): a launch with no process of the program by then
# is ended, its lldb's group and the program's processes by its path, said in the log, and launched again once; a second
# miss is the run's failure, exit 2, so a window or a baseline is NOT RECORDED rather than five minutes lost and passed.
# Usage: bash tools/verification/held_launch.sh <log> <alarm seconds> <output> <program> [argument...]
#   run from the directory the program is to run in; exits 0 when a launch started (the program's own verdict is in
#   <output>, read by the caller), 2 when neither did.
#        bash tools/verification/held_launch.sh --self-test
#   a planted program under the real lldb starts at once; under a planted `lldb` first on PATH that never starts it,
#   two misses and exit 2; under one that stalls once and then runs it, one launch again and exit 0.
set -u
if [ "${1:-}" = --self-test ]; then
    HERE=$(cd "$(dirname "$0")" && pwd)
    T=$(mktemp -d "${TMPDIR:-/tmp}/held_launch_self_test_XXXXXX")
    failures=0
    printf '#include <unistd.h>\nint main(void) { sleep(1); return 0; }\n' > "$T/program.c"
    cc -o "$T/program" "$T/program.c" || { echo "held_launch self-test: FAILED: the planted program did not build"; exit 1; }
    mkdir -p "$T/never" "$T/once"
    # The planted lldbs are programs of the test's own path (AQ353: a script that exec'd sleep left a process named
    # `sleep 600`, which no check of the test's directory could find): one never starts the program; one stalls the
    # first time and the second runs the program, the arguments after lldb's `--`.
    printf '#include <unistd.h>\nint main(void) { sleep(600); return 0; }\n' > "$T/never.c"
    printf '#include <fcntl.h>\n#include <string.h>\n#include <unistd.h>\nint main(int count, char **arguments) {\n    if (access("%s/stalled", F_OK) != 0) { close(open("%s/stalled", O_CREAT | O_WRONLY, 0644)); sleep(600); return 0; }\n    for (int at = 1; at < count; at++) { if (strcmp(arguments[at], "--") == 0 && at + 1 < count) { execv(arguments[at + 1], arguments + at + 1); } }\n    return 1;\n}\n' "$T" "$T" > "$T/once.c"
    cc -o "$T/never/lldb" "$T/never.c" && cc -o "$T/once/lldb" "$T/once.c" || { echo "held_launch self-test: FAILED: the planted lldbs did not build"; rm -rf "${T:?}"; exit 1; }
    bash "$HERE/held_launch.sh" "$T/real.log" 60 "$T/real.out" "$T/program"
    [ $? = 0 ] && ! grep -q "launched again" "$T/real.log" 2>/dev/null || { echo "held_launch self-test: FAILED: a launch the real lldb starts must pass at once"; failures=$((failures + 1)); }
    PATH="$T/never:$PATH" HELD_LAUNCH_START_SECONDS=1 bash "$HERE/held_launch.sh" "$T/never.log" 60 "$T/never.out" "$T/program"
    [ $? = 2 ] && grep -q "launched again" "$T/never.log" && grep -q "NOT STARTED twice" "$T/never.log" || { echo "held_launch self-test: FAILED: two launches that never start must fail the run, each said"; failures=$((failures + 1)); }
    PATH="$T/once:$PATH" HELD_LAUNCH_START_SECONDS=1 bash "$HERE/held_launch.sh" "$T/once.log" 60 "$T/once.out" "$T/program"
    [ $? = 0 ] && grep -q "launched again" "$T/once.log" && ! grep -q "NOT STARTED" "$T/once.log" || { echo "held_launch self-test: FAILED: a launch that stalls once must be launched again and pass"; failures=$((failures + 1)); }
    pgrep -f "$T/" > /dev/null && { echo "held_launch self-test: FAILED: a planted launch was left running"; failures=$((failures + 1)); }
    pkill -9 -f "$T/" 2>/dev/null
    rm -rf "${T:?}"
    echo "held_launch self-test: $([ $failures = 0 ] && echo passed || echo "$failures failed")"
    exit $([ $failures = 0 ] && echo 0 || echo 1)
fi
LOG=$1
ALARM=$2
OUT=$3
PROGRAM=$4
shift 4
START_SECONDS=${HELD_LAUNCH_START_SECONDS:-10} # set only by the self-test
say() { echo "$(date '+%F %T') $*" >> "$LOG"; }
# One launch: lldb in a process group of its own; 0 once a process of the program is seen and the launch has ended, 1
# when none was seen within START_SECONDS (the group and the program's processes then ended).
attempt() {
    perl -e 'setpgrp(0,0); alarm shift; exec @ARGV' "$ALARM" lldb --batch -o "process launch -X false" -k "bt 6" -k "process kill" -k quit -- "$PROGRAM" "$@" < /dev/null > "$OUT" 2>&1 &
    local job=$! waited=0
    while ! pgrep -f "^$PROGRAM( |$)" > /dev/null; do
        if ! kill -0 $job 2>/dev/null; then
            wait $job
            return 0 # ended before a poll saw it: it started, and its output says how it ended
        fi
        if [ $waited -ge $((START_SECONDS * 10)) ]; then
            kill -KILL -$job 2>/dev/null
            pkill -9 -f "^$PROGRAM( |$)" 2>/dev/null
            { wait $job; } 2>/dev/null
            return 1
        fi
        perl -e 'select(undef, undef, undef, 0.1)'
        waited=$((waited + 1))
    done
    wait $job
    pkill -9 -f "^$PROGRAM( |$)" 2>/dev/null && say "$(basename "$OUT"): a process of the program left behind, killed"
    return 0
}
if attempt "$@"; then
    exit 0
fi
say "$(basename "$OUT"): no process of $(basename "$PROGRAM") within ${START_SECONDS} s of lldb's launch (its output: $(tr -d '\r' < "$OUT" | grep -cE '^Process [0-9]+ launched|debugserver') lines of debugserver's or a launch); ended by its path and launched again"
if attempt "$@"; then
    exit 0
fi
say "$(basename "$OUT"): NOT STARTED twice: no process of $(basename "$PROGRAM") within ${START_SECONDS} s of either launch; the run fails"
exit 2
