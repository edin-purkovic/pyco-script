#!/bin/bash
# tools/verification/baseline.sh: a stage's recorded baseline (benchmarks/README.md, "The newest baseline"): the release
# runner's `--benchmark --against=<earlier baseline>`, alone on the machine (it times things), under lldb with a time
# limit, stdin from /dev/null, run from a copy of the binary at a path unique to this run so that its kill can reach no
# other run. The runner's own lines become the baseline under a header, written as git stores it: lldb ends the
# program's lines with a carriage return, which .gitattributes takes off at a commit, so a file kept with them would
# hash unlike its committed blob (AQ150). The baseline alone is hashed into the manifest. It refuses to start unless
# memory pressure is at level 1 (CLAUDE.md, the second amendment of 2026-11-03), and it runs under a claim of the gate's
# `timed` group, which is made at level 1 alone whatever the gate's ceiling (AQ343), given back at its end.
# AQ331: one launch is one draw, so the runner is launched five times whole and ten more times for fib_iterative alone,
# and baseline_lines.py writes each kernel's lines from its median launch by its optimized least time: every kernel's
# of five, fib_iterative's of fifteen (the ruling of 2026-11-20 on its two levels).
# Usage: bash tools/verification/baseline.sh <frozen tree> <earlier baseline, relative to it> <baseline to write>
#        <manifest to write> <scratch directory> <what it is, for the header> [runner]
#   runner: the release runner's name in the tree's build/release/bin, pyco-script-benchmark-tests unless given;
#   pyco-script-benchmark-tests-switch for a baseline's switch twin (12-2: m4a-baseline-switch.txt).
# The scratch directory holds the copied binary, each launch's output (whole_<k>.out, fib_iterative_<k>.out) and the
# progress log, baseline.log, RUN ENDED last.
set -u
TREE=$1
AGAINST=$2
OUT=$3
MANIFEST=$4
W=$5
WHAT=$6
RUNNER=${7:-pyco-script-benchmark-tests}
mkdir -p "$W" || exit 1
LOG=$W/baseline.log
say() { echo "$(date '+%F %T') $*" >> "$LOG"; }
level=$(sysctl -n kern.memorystatus_vm_pressure_level)
if [ "$level" != 1 ]; then
    say "NOT STARTED: memory pressure level $level, not 1; RUN ENDED"
    exit 1
fi
HERE=$(cd "$(dirname "$0")" && pwd)
GATE=$(python3 -I "$HERE/installed_gate.py")  # the installed gate (AQ338), else this tree's
claim=$(python3 -I "$GATE" acquire "baseline.sh: $WHAT" timed 1 $$ "$LOG") || { say "NOT STARTED: the gate failed; RUN ENDED"; exit 1; }
trap 'python3 -I "$GATE" release "$claim"' EXIT
B=$W/$RUNNER
cp "$TREE/build/release/bin/$RUNNER" "$B" || exit 1
say "RUN BEGINS the baseline, alone; pressure $level, swap $(sysctl -n vm.swapusage | awk '{print $6}'), free $(vm_stat | awk '/Pages free/ {print $3}'), load $(sysctl -n vm.loadavg)"
cd "$TREE" || exit 1
# One launch under lldb, its output to $1, its start held (held_launch.sh, AQ352: a launch with no process of the
# copy within its bound is ended and launched again once, and a second miss leaves the baseline NOT RECORDED), then any
# process of the copy left behind ended by its path.
launch() {
    local out=$1
    shift
    if ! bash "$HERE/held_launch.sh" "$LOG" 900 "$out" "$B" "$@"; then
        say "NOT RECORDED: $(basename "$out") did not start twice (AQ352); RUN ENDED"
        exit 1
    fi
    say "$(basename "$out"): $(grep -E 'exited with status|stop reason' "$out" | tail -1); fib_iterative $(tr -d '\r' < "$out" | grep -oE 'fib_iterative\(.*Pyco Script optimized [0-9.]+/[0-9.]+ ms' | grep -oE 'optimized [0-9.]+/[0-9.]+ ms')"
    pkill -9 -f "^$B" 2>/dev/null && say "killed a leftover $B"
}
outputs=()
for k in 1 2 3 4 5; do
    launch "$W/whole_$k.out" --benchmark --against="$AGAINST"
    outputs+=("$W/whole_$k.out")
done
for k in 6 7 8 9 10 11 12 13 14 15; do
    launch "$W/fib_iterative_$k.out" --benchmark fib_iterative_is_benchmarked
    outputs+=("$W/fib_iterative_$k.out")
done
{
    echo "# A recorded baseline (benchmarks/README.md, \"The newest baseline\"): \`$RUNNER --benchmark"
    echo "# --against=$AGAINST\`, its own output on release, alone on the machine: $WHAT, $(date '+%F')."
    echo "# Each kernel's lines are its median launch's by its optimized least time, of five whole launches, and"
    echo "# fib_iterative's of fifteen, ten of it alone (AQ331, tools/verification/baseline_lines.py); the rest the first's."
    echo "# Set a later run beside it: \`--benchmark --against=<this file>\`."
    python3 -I "$HERE/baseline_lines.py" "${outputs[@]}" 2> "$W/judged.txt"
} > "$OUT"
say "judged: $(tr '\n' ';' < "$W/judged.txt")"
# AQ337: recorded only when every launch exited 0, every kernel was judged by five launches and fib_iterative by
# fifteen; else the file is kept aside, never left to be taken for a baseline.
statuses=$(for out in "${outputs[@]}"; do grep -oE 'exited with status = -?[0-9]+' "$out" | tail -1 | grep -oE -- '-?[0-9]+$' || echo none; done)
clean=$(echo "$statuses" | grep -cx 0)
short=$(grep -E '^judged: ' "$W/judged.txt" | awk '{if (($2 == "fib_iterative" && $4 != 15) || ($2 != "fib_iterative" && $4 != 5)) print $2 "(" $4 ")"}' | tr '\n' ' ')
if [ "$clean" != "${#outputs[@]}" ] || [ -n "$short" ] || ! grep -q '^judged: fib_iterative by 15 ' "$W/judged.txt"; then
    mv "$OUT" "$W/not-recorded.txt"
    say "NOT RECORDED (AQ337): $clean of ${#outputs[@]} launches exited with status 0; kernels judged by other than five, fib_iterative by other than fifteen: ${short:-none}; the lines kept at $W/not-recorded.txt"
    say "RUN ENDED the baseline; load $(sysctl -n vm.loadavg)"
    exit 1
fi
if grep -q $'\r' "$OUT"; then
    say "THE BASELINE HOLDS A CARRIAGE RETURN"
    exit 1
fi
(cd "$(dirname "$OUT")" && shasum -a 256 "$(basename "$OUT")") > "$MANIFEST"
say "the baseline: $(grep -c '^pyco' "$OUT") lines; the whole launches' ends: $(grep -hE 'cases, .* failed' "$W"/whole_*.out | tr -d '\r' | tr '\n' ';')"
say "RUN ENDED the baseline; load $(sysctl -n vm.loadavg)"
