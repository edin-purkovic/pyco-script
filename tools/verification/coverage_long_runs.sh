#!/bin/bash
# tools/verification/coverage_long_runs.sh: the coverage-guided targets' long runs (plans/003 10 R21) on the fuzz preset,
# one target at a time, four processes (three when swap is high, the target's inputs the same), each on its own /dev/urandom seed printed in its log, each running the
# inputs given, its own mapped file and corpus file, a progress line about each minute, under lldb with perl's alarm at
# three hours in a process group of its own, any process of the binary left behind killed by its path; then each
# target's four corpora merged. lldb in batch mode passes a process's output on only when it stops, so each process's
# stdout and stderr go to files of their own (`process launch -o -e`), the stdout followed and timestamped into its
# progress log, and lldb's own output (a stop's reason and backtrace) to a third.
# A process that ends otherwise than "0 failed" leaves its mapped file: a finding, replayed and reduced by hand
# (--fuzz-reduce), and a hang while sharing rerun alone first. Results-only: it may share, within 10 processes.
# The machine's swap and memory logged at the start and the end, and a heartbeat line every five minutes, flagging swap
# grown by more than 1 GB; each process's resident memory beside its input count each minute (<process>.rss). A
# process that ends with no end line, no stop reason, no watchdog line and no target failure was killed by the system:
# said so, and its seed rerun. The bounds are compiled in (tests/spec/cases.h). Crash reports are counted by our
# binaries' exact names.
# Usage: bash tools/verification/coverage_long_runs.sh <log directory> <block inputs> <source inputs> <flight file>
mkdir -p "$1" || exit 1
W=$(cd "$1" && pwd)
TREE=$(cd "$(dirname "$0")/../.." && pwd)
BIN=$TREE/build/fuzz/bin/pyco-script-spec-tests
BLOCK_INPUTS=$2
SOURCE_INPUTS=$3
FLIGHT=$4
LOG=$W/step2.log
# The two targets one after the other, four processes each (CLAUDE.md, the amendment of 2026-10-28: swap grew during
# 10-3-3's shared long fuzzes, so the next shared run uses fewer processes): with no TARGETS given, this script runs
# itself once per target, both into the one log, each run's start and end logging the swap and memory.
if [ -z "${TARGETS:-}" ]; then
    for target in blocks sources; do
        TARGETS=$target bash "$0" "$@"
    done
    exit 0
fi
stamp() { while IFS= read -r line; do echo "$(date '+%Y-%m-%d %H:%M:%S') $line"; done; }
memory() { echo "$(sysctl -n vm.swapusage | sed 's/  */ /g'); $(memory_pressure 2>/dev/null | tail -1)"; }
swap_used() { sysctl -n vm.swapusage | sed -E 's/.*used = ([0-9]+)\..*/\1/'; }
SWAP_AT_START=$(swap_used)
# Each target's processes: four, or three when the swap in use is 3,000 MB or more as its run begins (CLAUDE.md, the
# amendment of 2026-10-28: swap grew during 10-3-3's shared runs, its sources run 3 x 4,200,000), the target's inputs
# in all the same: the inputs given are each process's at four.
PROCESSES=${LONG_RUN_PROCESSES:-4} # long_fuzzes.py's processes:N, each one heavy run (CLAUDE.md, 2026-11-05)
if [ "$(swap_used)" -ge 3000 ] && [ $PROCESSES -gt 3 ]; then
    PROCESSES=3 # only ever lowered: the count given is the cap's
fi
BLOCK_INPUTS=$((BLOCK_INPUTS * 4 / PROCESSES))
SOURCE_INPUTS=$((SOURCE_INPUTS * 4 / PROCESSES))
echo "$(date '+%Y-%m-%d %H:%M:%S') RUN BEGINS: the coverage long runs, $TARGETS: $PROCESSES processes of $([ $TARGETS = blocks ] && echo $BLOCK_INPUTS || echo $SOURCE_INPUTS) inputs at once (swap used $(swap_used) MB); crash reports before: $(ls ~/Library/Logs/DiagnosticReports | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-')" >> $LOG
echo "$(date '+%Y-%m-%d %H:%M:%S') memory at the start: $(memory)" >> $LOG
echo $LOG >> $FLIGHT
runs=""
followers=""
seeds=""
for target in $TARGETS; do
    for k in $(seq 1 $PROCESSES); do
        seed=$(od -An -N8 -tu8 /dev/urandom | tr -d ' ')
        if [ $target = blocks ]; then inputs=$BLOCK_INPUTS; every=600000; else inputs=$SOURCE_INPUTS; every=40000; fi
        out=$W/${target}_$k.log
        base=$W/${target}_$k
        rm -f $base.mapped $base.corpus $base.stdout $base.stderr $base.lldb
        : > $base.stdout
        echo $out >> $FLIGHT
        echo "$(date '+%Y-%m-%d %H:%M:%S') ${target}_$k: seed $seed, $inputs inputs" >> $LOG
        seeds="$seeds ${target}_$k:$seed"
        rm -f $base.rss
        (tail -n +1 -F $base.stdout 2>/dev/null | stamp > $out) &
        followers="$followers $!"
        perl -e 'setpgrp(0,0); alarm 10800; exec @ARGV' lldb --batch -o "process launch -o $base.stdout -e $base.stderr" -k "bt 32" -k quit -- $BIN ${target}_fuzzed_by_coverage --iterations=$inputs --case-seconds=0 --seed=$seed --fuzz-progress=$every --fuzz-mapped=$base.mapped --fuzz-corpus=$base.corpus < /dev/null > $base.lldb 2>&1 &
        runs="$runs $!"
    done
done
(while true; do sleep 300; grown=$(( $(swap_used) - SWAP_AT_START )); flag=""; [ $grown -gt 1024 ] && flag="; SWAP GREW by $grown MB since the start"; echo "$(date '+%Y-%m-%d %H:%M:%S') heartbeat: $(pgrep -f "^$BIN" | wc -l | tr -d ' ') processes running; $(memory)$flag" >> $LOG; done) &
heartbeat=$!
(while true; do sleep 60; for pair in $seeds; do name=${pair%%:*}; seed=${pair#*:}; pid=$(pgrep -f -- "^$BIN .*--seed=$seed " | head -1); [ -n "$pid" ] || continue; echo "$(date '+%Y-%m-%d %H:%M:%S') rss $(ps -o rss= -p $pid | tr -d ' ') KB at $(grep -o '[0-9]* inputs,' $W/$name.stdout | tail -1 | tr -d ,)" >> $W/$name.rss; done; done) &
sampler=$!
wait $runs
kill $heartbeat $sampler 2>/dev/null
sleep 2
kill $followers 2>/dev/null
pkill -f "tail -n \+1 -F $W/" 2>/dev/null
pkill -f "^$BIN" && echo "$(date '+%Y-%m-%d %H:%M:%S') survivors killed" >> $LOG
for target in $TARGETS; do
    corpora=""
    for k in $(seq 1 $PROCESSES); do
        out=$W/${target}_$k.log
        base=$W/${target}_$k
        # lldb_verdict.sh's rule on the split files (AQ118): the summary, nothing stopped, and the exit of status 0 lldb
        # printed, so an exit past the summary, a leak report's, is a finding too.
        if grep -q '1 cases, [0-9]* checks, 0 failed' $base.stdout && ! grep -q 'stop reason' $base.lldb && grep -q 'exited with status = 0 ' $base.lldb && [ -f $base.corpus ]; then
            corpora="$corpora,$W/${target}_$k.corpus"
            verdict="ended"
        elif ! cat $base.stdout $base.stderr $base.lldb | grep -q -E 'ended after|stop reason|passed its|fuzz failure'; then
            verdict="KILLED: it ended with no end line, stop reason, watchdog line or target failure, so the system ended it; its seed reruns"
        else
            verdict="FINDING: it did not end with 0 failed; its mapped file is $W/${target}_$k.mapped"
        fi
        echo "$(date '+%Y-%m-%d %H:%M:%S') ${target}_$k: $verdict; $(cat $base.stdout $base.stderr $base.lldb | tr -d '\r' | grep -E 'ended after|input [0-9]+ of seed|stop reason|passed its|fuzz failure' | tr '\n' ' ' | cut -c1-600)" >> $LOG
    done
    if [ -n "$corpora" ]; then
        out=$W/${target}_merge.log
        perl -e 'setpgrp(0,0); alarm 3600; exec @ARGV' lldb --batch -o "process launch -o $W/${target}_merge.stdout -e $W/${target}_merge.stderr" -k "bt 32" -k quit -- $BIN ${target}_fuzzed_by_coverage --case-seconds=0 --fuzz-merge=${corpora#,} --fuzz-corpus=$W/${target}_merged.corpus < /dev/null > $W/${target}_merge.lldb 2>&1
        cat $W/${target}_merge.stdout $W/${target}_merge.stderr | stamp > $out
        pkill -f "^$BIN" && echo "$(date '+%Y-%m-%d %H:%M:%S') survivors killed" >> $LOG
        echo "$(date '+%Y-%m-%d %H:%M:%S') ${target}: $(grep -E 'the merge kept|cases, ' $out | sed 's/^[0-9-]* [0-9:]* //' | tr '\n' ' ')" >> $LOG
    fi
done
echo "$(date '+%Y-%m-%d %H:%M:%S') memory at the end: $(memory); swap grew by $(( $(swap_used) - SWAP_AT_START )) MB" >> $LOG
echo "$(date '+%Y-%m-%d %H:%M:%S') crash reports after: $(ls ~/Library/Logs/DiagnosticReports | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-')" >> $LOG
echo "$(date '+%Y-%m-%d %H:%M:%S') RUN ENDED" >> $LOG
