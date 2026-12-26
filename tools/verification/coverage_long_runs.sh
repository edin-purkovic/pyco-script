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
# Each process, and each merge, takes its slot through pyco-script's gate (gate.py, AQ159), group `long-fuzz` at
# LONG_RUN_LIMIT (long_fuzzes.py's limit:N, 1 unless given), or the gate's long-limit when one is written (AQ284,
# read at each claim), before it starts, and gives it back when it ends: a
# target's four processes, each with its own inputs, run that many at a time, so a smaller limit takes longer and runs
# no fewer inputs, and no process gets more than its alarm was set for. The gate's waits are said in the log.
# The hold now (gate.py, AQ305): each process's job looks for the hold's end mark every 5 seconds; when it is there the
# job ends the process's group and the binary's process of its seed, says so, gives no verdict, and once its slot is
# given again (the hold lifted) reruns the process whole with the same seed and files made afresh. A merge, minutes
# long, ends at its boundary as before. long_fuzzes.py's `self-test coverage-hold` holds this on a planted binary.
# Usage: bash tools/verification/coverage_long_runs.sh <log directory> <block inputs> <source inputs> <flight file>
mkdir -p "$1" || exit 1
W=$(cd "$1" && pwd)
TREE=$(cd "$(dirname "$0")/../.." && pwd)
BIN=$TREE/build/fuzz/bin/pyco-script-spec-tests
BLOCK_INPUTS=$2
SOURCE_INPUTS=$3
FLIGHT=$4
LOG=$W/step2.log
GATE=$(python3 -I "$TREE/tools/verification/installed_gate.py")  # the installed gate (AQ338), else the tree's
LIMIT=${LONG_RUN_LIMIT:-1}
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
# The watchdog's list of logs in flight: a log joins it as its process starts and leaves it when the process ends (AQ161
# ruling 4: ended logs stayed, so the watchdog called them quiet), each change made under a lock on the list, which
# long_fuzzes.py's changes take too.
flight() { python3 -I -c 'import fcntl, sys
path, change, line = sys.argv[1], sys.argv[2], sys.argv[3]
with open(path, "a+") as f:
    fcntl.flock(f, fcntl.LOCK_EX)
    f.seek(0)
    kept = [l for l in f.read().split() if l != line]
    kept += [line] if change == "add" else []
    f.seek(0)
    f.truncate()
    f.write("".join(l + "\n" for l in kept))' "$FLIGHT" "$1" "$2"; }
memory() { echo "$(sysctl -n vm.swapusage | sed 's/  */ /g'); $(memory_pressure 2>/dev/null | tail -1)"; }
swap_used() { sysctl -n vm.swapusage | sed -E 's/.*used = ([0-9]+)\..*/\1/'; }
SWAP_AT_START=$(swap_used)
# Each target's processes: four, or three when the swap in use is 3,000 MB or more as its run begins (CLAUDE.md, the
# amendment of 2026-10-28: swap grew during 10-3-3's shared runs, its sources run 3 x 4,200,000), the target's inputs
# in all the same: the inputs given are each process's at four.
PROCESSES=4 # how many run at once is the gate's, at LIMIT (CLAUDE.md, 2026-11-05: each one heavy run)
if [ "$(swap_used)" -ge 3000 ]; then
    PROCESSES=3
fi
BLOCK_INPUTS=$((BLOCK_INPUTS * 4 / PROCESSES))
SOURCE_INPUTS=$((SOURCE_INPUTS * 4 / PROCESSES))
echo "$(date '+%Y-%m-%d %H:%M:%S') RUN BEGINS: the coverage long runs, $TARGETS: $PROCESSES processes of $([ $TARGETS = blocks ] && echo $BLOCK_INPUTS || echo $SOURCE_INPUTS) inputs, $LIMIT at a time through the gate (swap used $(swap_used) MB); crash reports before: $(ls ~/Library/Logs/DiagnosticReports | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-')" >> $LOG
echo "$(date '+%Y-%m-%d %H:%M:%S') memory at the start: $(memory)" >> $LOG
flight add $LOG
# A process's verdict, written as the process ends, so a finding is in the log at once, not when the target's last
# process ends (AQ163). lldb_verdict.sh's rule on the split files (AQ118): the summary, nothing stopped, and the exit
# of status 0 lldb printed, so an exit past the summary, a leak report's, is a finding too.
ended_clean() { local base=$W/${1}_$2; grep -q '1 cases, [0-9]* checks, 0 failed' $base.stdout && ! grep -q 'stop reason' $base.lldb && grep -q 'exited with status = 0 ' $base.lldb && [ -f $base.corpus ]; }
verdict() {
    local target=$1 k=$2 base=$W/${1}_$2 said
    if ended_clean $target $k; then
        said="ended"
    elif ! cat $base.stdout $base.stderr $base.lldb | grep -q -E 'ended after|stop reason|passed its|fuzz failure'; then
        said="KILLED: it ended with no end line, stop reason, watchdog line or target failure, so the system ended it; its seed reruns"
    else
        said="FINDING: it did not end with 0 failed; its mapped file is $W/${target}_$k.mapped"
    fi
    echo "$(date '+%Y-%m-%d %H:%M:%S') ${target}_$k: $said; $(cat $base.stdout $base.stderr $base.lldb | tr -d '\r' | grep -E 'ended after|input [0-9]+ of seed|stop reason|passed its|fuzz failure' | tr '\n' ' ' | cut -c1-600)" >> $LOG
}
runs=""
followers=""
# The processes' seeds as they start, for the sampler, which starts before them: they start one by one as the gate
# gives slots.
SEEDS=$W/${TARGETS}_seeds.txt
: > $SEEDS
(while true; do sleep 300; grown=$(( $(swap_used) - SWAP_AT_START )); flag=""; [ $grown -gt 1024 ] && flag="; SWAP GREW by $grown MB since the start"; echo "$(date '+%Y-%m-%d %H:%M:%S') heartbeat: $(pgrep -f "^$BIN" | wc -l | tr -d ' ') processes running; $(memory)$flag" >> $LOG; done) &
heartbeat=$!
# Each process's footprint (phys_footprint, as `footprint` gives it; CLAUDE.md, AQ101, AQ162), and its resident memory
# beside it, a minute apart: resident far above the footprint is freed pages the allocator has not given back.
footprint_kb() { footprint -p "$1" 2>/dev/null | sed -nE 's/.*Footprint: ([0-9.]+) (B|KB|MB|GB).*/\1 \2/p' | head -1 | awk '{v = $1; if ($2 == "B") v /= 1024; if ($2 == "MB") v *= 1024; if ($2 == "GB") v *= 1048576; printf "%d", v}'; }
(while true; do sleep 60; for pair in $(cat $SEEDS); do name=${pair%%:*}; seed=${pair#*:}; pid=$(pgrep -f -- "^$BIN .*--seed=$seed " | head -1); [ -n "$pid" ] || continue; echo "$(date '+%Y-%m-%d %H:%M:%S') footprint $(footprint_kb $pid) KB, resident $(ps -o rss= -p $pid | tr -d ' ') KB at $(grep -o '[0-9]* inputs,' $W/$name.stdout | tail -1 | tr -d ,)" >> $W/$name.rss; done; done) &
sampler=$!
for target in $TARGETS; do
    for k in $(seq 1 $PROCESSES); do
        seed=$(od -An -N8 -tu8 /dev/urandom | tr -d ' ')
        if [ $target = blocks ]; then inputs=$BLOCK_INPUTS; every=600000; else inputs=$SOURCE_INPUTS; every=40000; fi
        out=$W/${target}_$k.log
        base=$W/${target}_$k
        rm -f $base.mapped $base.corpus $base.stdout $base.stderr $base.lldb
        : > $base.stdout
        claim=$(python3 -I $GATE acquire "coverage long run ${target}_$k" long-fuzz $(python3 -I $GATE long-limit-of $LIMIT) $$ $LOG) || { echo "$(date '+%Y-%m-%d %H:%M:%S') ${target}_$k: NOT STARTED, the gate failed" >> $LOG; continue; }
        flight add $out
        # The watchdog's limit by process (005/11 R13): its own alarm and its mapped file, a path its command names and
        # no other process's, a line of the log directory's limits.txt (audit/watchdog.sh --limits).
        echo "10800 $base.mapped" >> $W/limits.txt
        echo "$(date '+%Y-%m-%d %H:%M:%S') ${target}_$k: seed $seed, $inputs inputs" >> $LOG
        echo "${target}_$k:$seed" >> $SEEDS
        rm -f $base.rss
        (tail -n +1 -F $base.stdout 2>/dev/null | stamp > $out) &
        followers="$followers $!"
        # The process and its slot's return in one background job, so the next process's claim waits for this one's end;
        # while the hold has its end mark, the process is ended and rerun whole, its seed the same (AQ305).
        (while true; do
             perl -e 'setpgrp(0,0); alarm 10800; exec @ARGV' lldb --batch -o "process launch -o $base.stdout -e $base.stderr" -k "bt 32" -k "process kill" -k quit -- $BIN ${target}_fuzzed_by_coverage --iterations=$inputs --case-seconds=0 --seed=$seed --fuzz-progress=$every --fuzz-mapped=$base.mapped --fuzz-corpus=$base.corpus < /dev/null > $base.lldb 2>&1 &
             job=$!
             ended=0
             while kill -0 $job 2>/dev/null; do
                 if python3 -I $GATE ends; then
                     kill -KILL -$job 2>/dev/null
                     pkill -9 -f -- "^$BIN ${target}_fuzzed_by_coverage .*--seed=$seed "
                     ended=1
                     break
                 fi
                 sleep 5
             done
             wait $job
             python3 -I $GATE release $claim
             [ $ended = 1 ] || break
             echo "$(date '+%Y-%m-%d %H:%M:%S') ${target}_$k: ended at the hold (gate.py hold now, AQ305): no verdict; rerun whole with seed $seed once the hold is lifted" >> $LOG
             rm -f $base.mapped $base.corpus $base.stderr $base.lldb
             : > $base.stdout
             claim=$(python3 -I $GATE acquire "coverage long run ${target}_$k" long-fuzz $(python3 -I $GATE long-limit-of $LIMIT) $$ $LOG) || { echo "$(date '+%Y-%m-%d %H:%M:%S') ${target}_$k: NOT RERUN, the gate failed" >> $LOG; ended=2; break; }
         done
         [ $ended = 2 ] || verdict $target $k
         flight remove $out) &
        runs="$runs $!"
    done
done
wait $runs
kill $heartbeat $sampler 2>/dev/null
sleep 2
kill $followers 2>/dev/null
pkill -f "tail -n \+1 -F $W/" 2>/dev/null
pkill -f "^$BIN" && echo "$(date '+%Y-%m-%d %H:%M:%S') survivors killed" >> $LOG
for target in $TARGETS; do
    corpora=""
    for k in $(seq 1 $PROCESSES); do
        ended_clean $target $k && corpora="$corpora,$W/${target}_$k.corpus"
    done
    if [ -n "$corpora" ]; then
        out=$W/${target}_merge.log
        claim=$(python3 -I $GATE acquire "coverage merge $target" long-fuzz $(python3 -I $GATE long-limit-of $LIMIT) $$ $LOG)
        perl -e 'setpgrp(0,0); alarm 3600; exec @ARGV' lldb --batch -o "process launch -o $W/${target}_merge.stdout -e $W/${target}_merge.stderr" -k "bt 32" -k "process kill" -k quit -- $BIN ${target}_fuzzed_by_coverage --case-seconds=0 --fuzz-merge=${corpora#,} --fuzz-corpus=$W/${target}_merged.corpus < /dev/null > $W/${target}_merge.lldb 2>&1
        cat $W/${target}_merge.stdout $W/${target}_merge.stderr | stamp > $out
        python3 -I $GATE release $claim
        pkill -f "^$BIN" && echo "$(date '+%Y-%m-%d %H:%M:%S') survivors killed" >> $LOG
        echo "$(date '+%Y-%m-%d %H:%M:%S') ${target}: $(grep -E 'the merge kept|cases, ' $out | sed 's/^[0-9-]* [0-9:]* //' | tr '\n' ' ')" >> $LOG
    fi
done
echo "$(date '+%Y-%m-%d %H:%M:%S') memory at the end: $(memory); swap grew by $(( $(swap_used) - SWAP_AT_START )) MB" >> $LOG
echo "$(date '+%Y-%m-%d %H:%M:%S') crash reports after: $(ls ~/Library/Logs/DiagnosticReports | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-')" >> $LOG
flight remove $LOG
echo "$(date '+%Y-%m-%d %H:%M:%S') RUN ENDED" >> $LOG
