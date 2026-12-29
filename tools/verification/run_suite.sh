#!/bin/bash
# tools/verification/run_suite.sh: one suite run by hand on the repository's own build, a quick check: under lldb with
# perl's alarm in a process group of its own, anything of the binary left behind killed by its full path, our crash
# reports counted before and after by our binaries' exact names. Its output goes to <label>.stdout, .stderr and .lldb in
# the log directory, and one line of result to quick.log there, between RUN BEGINS and RUN ENDED, led by lldb's verdict
# (lldb_verdict.sh, AQ118: under lldb a crash writes no report, so the verdict is read from lldb's own output). It ends
# with that verdict: 0 when the suite passed, 1 when it did not (AQ702: it ended with 0 either way, and a watch that read
# the exit alone said that no suite had failed).
# Usage: bash tools/verification/run_suite.sh <log directory> <label> <preset> <suite binary> [argument...]
#   e.g. bash tools/verification/run_suite.sh /tmp/s/quick runner debug pyco-script-runner-tests
# `bash tools/verification/run_suite.sh self-test` runs a planted trap, a program whose case fails and a passing one
# through it, each a binary of its own given as RUN_SUITE_BINARY, holds each one's line and its exit, and prints
# `run_suite self-test: passed` or what failed.
source "$(dirname "$0")/lldb_verdict.sh"
if [ "${1:-}" = self-test ]; then
    D=$(mktemp -d)
    failed=0
    printf '#include <stdio.h>\nint main(void) { printf("trap: 1 cases, 1 checks, 0 failed\\n"); __builtin_trap(); }\n' > $D/trap.c
    printf '#include <stdio.h>\nint main(void) { printf("fail: 1 cases, 1 checks, 1 failed\\n"); return 1; }\n' > $D/fail.c
    printf '#include <stdio.h>\nint main(void) { printf("pass: 1 cases, 1 checks, 0 failed\\n"); return 0; }\n' > $D/pass.c
    cc -o $D/trap $D/trap.c && cc -o $D/fail $D/fail.c && cc -o $D/pass $D/pass.c || { echo "run_suite self-test: FAILED: the planted programs did not build"; exit 1; }
    for planted in "trap FAILED 1" "fail FAILED 1" "pass passed 0"; do
        read -r name verdict ends <<< "$planted"
        RUN_SUITE_BINARY=$D/$name bash "$0" $D/logs $name debug $name
        ended=$?
        grep -qE " $name: $verdict " $D/logs/quick.log || { echo "run_suite self-test: FAILED: $name was not $verdict: $(grep " $name: " $D/logs/quick.log)"; failed=1; }
        [ $ended = $ends ] || { echo "run_suite self-test: FAILED: $name ended with $ended, not $ends"; failed=1; }
    done
    rm -rf $D
    [ $failed = 0 ] && echo "run_suite self-test: passed"
    exit $failed
fi
mkdir -p "$1" || exit 1
Q=$(cd "$1" && pwd)
LABEL=$2; PRESET=$3; SUITE=$4; shift 4
TREE=$(cd "$(dirname "$0")/../.." && pwd)
B=${RUN_SUITE_BINARY:-$TREE/build/$PRESET/bin/$SUITE}
LOG=$Q/quick.log
now() { date '+%Y-%m-%d %H:%M:%S'; }
ours() {
    ls ~/Library/Logs/DiagnosticReports 2>/dev/null | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-'
}
echo "$(now) RUN BEGINS: $LABEL: $PRESET $SUITE $*; crash reports (ours) before: $(ours)" >> $LOG
rm -f $Q/$LABEL.stdout $Q/$LABEL.stderr $Q/$LABEL.lldb
# The suite's own alarm, on the clock, is for a launch that hangs: a case that works past its limit or waits past four
# times it is the runner's to end (tests/test/test.cpp). At 1,200 s, then at 3,600, it stopped a sanitize suite that was
# passing, at a load of 130 and of 187.
perl -e 'setpgrp(0,0); alarm 10800; exec @ARGV' lldb --batch -o "process launch -o $Q/$LABEL.stdout -e $Q/$LABEL.stderr" -k "bt 8" -k "process kill" -k quit -- $B "$@" < /dev/null > $Q/$LABEL.lldb 2>&1
pkill -f "^$B( |$)" && echo "$(now) $LABEL: left behind, killed" >> $LOG
cat $Q/$LABEL.stdout $Q/$LABEL.stderr $Q/$LABEL.lldb > $Q/$LABEL.all 2>/dev/null
VERDICT=$(lldb_verdict $Q/$LABEL.all $SUITE)
echo "$(now) $LABEL: $VERDICT $(grep -hE '^FAIL|cases,|: peak memory ' $Q/$LABEL.stdout $Q/$LABEL.stderr | cut -c1-300 | tr '\n' ' ') $(grep -E 'exited with status|stop reason' $Q/$LABEL.lldb)" >> $LOG
echo "$(now) crash reports (ours) after: $(ours)" >> $LOG
echo "$(now) RUN ENDED" >> $LOG
[ "$VERDICT" = passed ]
