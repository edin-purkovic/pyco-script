#!/bin/bash
# tools/verification/baseline.sh: a stage's recorded baseline (benchmarks/README.md, "The newest baseline"): the release
# runner's `--benchmark --against=<earlier baseline>`, alone on the machine (it times things), under lldb with a time
# limit, stdin from /dev/null, run from a copy of the binary at a path unique to this run so that its kill can reach no
# other run. The runner's own lines become the baseline under a header, written as git stores it: lldb ends the
# program's lines with a carriage return, which .gitattributes takes off at a commit, so a file kept with them would
# hash unlike its committed blob (AQ150). The baseline alone is hashed into the manifest. It refuses to start unless
# memory pressure is at level 1 (CLAUDE.md, the second amendment of 2026-11-03).
# Usage: bash tools/verification/baseline.sh <frozen tree> <earlier baseline, relative to it> <baseline to write>
#        <manifest to write> <scratch directory> <what it is, for the header>
# The scratch directory holds the copied binary, the run's output and the progress log, baseline.log, RUN ENDED last.
set -u
TREE=$1
AGAINST=$2
OUT=$3
MANIFEST=$4
W=$5
WHAT=$6
mkdir -p "$W" || exit 1
LOG=$W/baseline.log
say() { echo "$(date '+%F %T') $*" >> "$LOG"; }
level=$(sysctl -n kern.memorystatus_vm_pressure_level)
if [ "$level" != 1 ]; then
    say "NOT STARTED: memory pressure level $level, not 1; RUN ENDED"
    exit 1
fi
B=$W/pyco-script-benchmark-tests
cp "$TREE/build/release/bin/pyco-script-benchmark-tests" "$B" || exit 1
say "RUN BEGINS the baseline, alone; pressure $level, swap $(sysctl -n vm.swapusage | awk '{print $6}'), free $(vm_stat | awk '/Pages free/ {print $3}'), load $(sysctl -n vm.loadavg)"
cd "$TREE" || exit 1
perl -e 'alarm 900; exec @ARGV' lldb --batch -o "process launch -X false" -k "bt 6" -k quit -- "$B" --benchmark --against="$AGAINST" < /dev/null > "$W/run.out" 2>&1
say "the run: $(grep -E 'exited with status|stop reason' "$W/run.out" | tail -1)"
pkill -9 -f "^$B" 2>/dev/null && say "killed a leftover $B"
{
    echo "# A recorded baseline (benchmarks/README.md, \"The newest baseline\"): \`pyco-script-benchmark-tests --benchmark"
    echo "# --against=$AGAINST\`, its own output on release, alone on the machine: $WHAT, $(date '+%F')."
    echo "# Set a later run beside it: \`--benchmark --against=<this file>\`."
    grep -E '^pyco-script-benchmark-tests: ' "$W/run.out" | tr -d '\r'
} > "$OUT"
if grep -q $'\r' "$OUT"; then
    say "THE BASELINE HOLDS A CARRIAGE RETURN"
    exit 1
fi
(cd "$(dirname "$OUT")" && shasum -a 256 "$(basename "$OUT")") > "$MANIFEST"
say "the baseline: $(grep -c '^pyco' "$OUT") lines; $(grep -E 'cases, .* failed' "$W/run.out" | tail -1); $(grep -E 'benchmarks compared' "$W/run.out" | tail -1)"
say "RUN ENDED the baseline; load $(sysctl -n vm.loadavg)"
