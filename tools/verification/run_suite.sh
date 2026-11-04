#!/bin/bash
# tools/verification/run_suite.sh: one suite run by hand on the repository's own build, a quick check: under lldb with
# perl's alarm in a process group of its own, anything of the binary left behind killed by its full path, our crash
# reports counted before and after by our binaries' exact names. Its output goes to <label>.stdout, .stderr and .lldb in
# the log directory, and one line of result to quick.log there, between RUN BEGINS and RUN ENDED.
# Usage: bash tools/verification/run_suite.sh <log directory> <label> <preset> <suite binary> [argument...]
#   e.g. bash tools/verification/run_suite.sh /tmp/s/quick runner debug pyco-script-runner-tests
mkdir -p "$1" || exit 1
Q=$(cd "$1" && pwd)
LABEL=$2; PRESET=$3; SUITE=$4; shift 4
TREE=$(cd "$(dirname "$0")/../.." && pwd)
B=$TREE/build/$PRESET/bin/$SUITE
LOG=$Q/quick.log
now() { date '+%Y-%m-%d %H:%M:%S'; }
ours() {
    ls ~/Library/Logs/DiagnosticReports 2>/dev/null | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-'
}
echo "$(now) RUN BEGINS: $LABEL: $PRESET $SUITE $*; crash reports (ours) before: $(ours)" >> $LOG
rm -f $Q/$LABEL.stdout $Q/$LABEL.stderr $Q/$LABEL.lldb
perl -e 'setpgrp(0,0); alarm 1200; exec @ARGV' lldb --batch -o "process launch -o $Q/$LABEL.stdout -e $Q/$LABEL.stderr" -k "bt 8" -k quit -- $B "$@" < /dev/null > $Q/$LABEL.lldb 2>&1
pkill -f "^$B( |$)" && echo "$(now) $LABEL: left behind, killed" >> $LOG
echo "$(now) $LABEL: $(grep -hE '^FAIL|cases,|: peak memory ' $Q/$LABEL.stdout $Q/$LABEL.stderr | cut -c1-300 | tr '\n' ' ') $(grep -E 'exited with status|stop reason' $Q/$LABEL.lldb)" >> $LOG
echo "$(now) crash reports (ours) after: $(ours)" >> $LOG
echo "$(now) RUN ENDED" >> $LOG
