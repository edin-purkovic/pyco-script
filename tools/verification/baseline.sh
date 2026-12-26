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
# 006/05 R9: a whole launch is a batch, its control in its own lines, and fib_iterative's ten are one, with one launch
# of the control's after them (batch_control.sh). A batch void by itself is kept as <name>.void<n> and runs again; void
# three times, the baseline is NOT RECORDED. Of the others the largest group whose controls lie within 5% of each other
# is kept, its first five wholes and its first ten of fib_iterative the baseline's; the log and the header name those
# left out, and more than three of them end the run. The copied runner runs the control once, untimed, before the first.
# Usage: bash tools/verification/baseline.sh <frozen tree> <earlier baseline, relative to it> <baseline to write>
#        <manifest to write> <scratch directory> <what it is, for the header> [runner]
#   runner: the release runner's name in the tree's build/release/bin, pyco-script-benchmark-tests unless given;
#   pyco-script-benchmark-tests-switch for a baseline's switch twin (12-2: m4a-baseline-switch.txt).
# The scratch directory holds the copied binary, each launch's output (whole_<k>.out, fib_iterative_<k>.out), the
# batches' controls (controls) and the progress log, baseline.log, RUN ENDED last.
#        bash tools/verification/baseline.sh --self-test
#   on a stand-in runner: a clean baseline is written, and so is one whose first launch, whose third, or whose third and
#   fourth are odd by the control, each named and none among its lines; one of launches that never agree, one of a batch
#   void three times, one whose first launch gives no line of a kernel the runner lists, and one short of a kernel's
#   line are not, and leave no file; and batch_control.sh's group, among them two of one size and two that overlap.
set -u
if [ "${1:-}" = --self-test ]; then
    HERE=$(cd "$(dirname "$0")" && pwd)
    T=$(mktemp -d "${TMPDIR:-/tmp}/baseline_sh_self_test_XXXXXX")
    failures=0
    fail() { echo "baseline.sh self-test: FAILED: $*"; failures=$((failures + 1)); }
    # The stand-in's kernels are hash, passed and fib_iterative; $T/plant says what is wrong, a line each: a kernel one
    # launch gives no line of, by the launch's file, or a launch's control, by its file and the figure. hash reads 10.00
    # ms, and 1.00 where a control is planted, so a baseline that took its lines from an odd launch shows it.
    cat > $T/launch <<'STAND'
#!/bin/bash
T=$(dirname "$0"); out=$1; shift; name=$(basename "$out" .out); kernels="hash passed fib_iterative"
plain=$(sed -n "s/^$name \([0-9.]*\)$/\1/p" $T/plant); least=${plain:+1.00}; plain=${plain:-1.00}
case "$*" in
    --list) for kernel in $kernels; do echo "  ${kernel}_is_benchmarked"; done > "$out"; exit 0;;
    *_is_benchmarked) kernels=${*##* }; kernels=${kernels%_is_benchmarked};;
esac
{
    echo "pyco-script-benchmark-tests: waited 0 s for a quiet machine, load 2.00"
    for kernel in $kernels; do
        grep -qx "$name $kernel" $T/plant && continue
        echo "pyco-script-benchmark-tests: $kernel(1): C++ $plain/1.10 ms Pyco Script O0 9.00/9.00 ms Pyco Script optimized ${least:-10.00}/11.00 ms"
    done
    echo "Process 1 exited with status = 0 (0x00000000)"
} > "$out"
STAND
    printf '#!/bin/bash\necho 1.00\n' > $T/calm
    chmod +x $T/launch $T/calm
    export BASELINE_LAUNCH=$T/launch BATCH_LOADS=$T/calm BATCH_APART=1
    planted() { # <name> <plant>...
        local name=$1; shift
        printf '%s\n' "$@" > $T/plant
        bash "$HERE/baseline.sh" $T none $T/$name.txt $T/$name.sha256 $T/$name "planted" > /dev/null 2>&1
    }
    left_out() { # <name> <the launches left out, as the header names them>
        [ -s $T/$1.txt ] && grep -qF "# within 5% of each other: $2; " $T/$1.txt && ! grep -q 'optimized 1\.00/' $T/$1.txt || fail "$1: a baseline without $2: $(grep '^#' $T/$1.txt 2>/dev/null | tail -2 | tr '\n' ' ') $(tail -1 $T/$1/baseline.log)"
    }
    agree() { # <the names kept>|<the count left out> <name>=<figure>...
        local want=$1 given; shift
        : > $T/agree
        for given in "$@"; do echo "${given%%=*} ${given#*=}" >> $T/agree; done
        batch_agree $T/agree
        [ "$BATCH_KEPT|$BATCH_LEFT" = "$want" ] || fail "the group of $*: $BATCH_KEPT|$BATCH_LEFT, not $want"
    }
    . "$HERE/batch_control.sh"
    agree "b c d|1" a=12.81 b=12.01 c=12.01 d=12.01
    agree "a b d|1" a=1.00 b=1.01 c=1.20 d=1.00
    agree "a c|2" a=1.00 b=1.20 c=1.01 d=1.21
    agree "b d|2" a=1.20 b=1.00 c=1.21 d=1.01
    agree "a b|1" a=1.00 b=1.04 c=1.08
    agree "b d e|2" a=1.00 b=1.04 c=1.50 d=1.08 e=1.09
    planted clean none && [ "$(grep -c '^pyco.*optimized' $T/clean.txt)" = 3 ] && [ -s $T/clean.sha256 ] || fail "a clean baseline must be written: $(tail -1 $T/clean/baseline.log)"
    grep -q 'within 5% of each other' $T/clean.txt && fail "a clean baseline names no launch left out: $(grep within $T/clean.txt)"
    planted odd "whole_1 1.20"; left_out odd "whole_1 1.20"
    planted third "whole_3 1.20"; left_out third "whole_3 1.20"
    planted pairs "whole_3 1.20" "whole_4 1.21"; left_out pairs "whole_3 1.20, whole_4 1.21"
    planted alone "fib_iterative_control_1 1.20"; left_out alone "fib_iterative_1 1.20"
    [ "$(ls $T/alone | grep -c '^fib_iterative_[0-9]*\.out$')" = 20 ] || fail "fib_iterative's ten must run again when their control is odd: $(ls $T/alone | tr '\n' ' ')"
    planted apart "whole_1 1.00" "whole_2 1.20" "whole_3 1.44" "whole_4 1.73" "whole_5 2.07" && fail "launches that never agree must fail the baseline"
    grep -q 'NOT RECORDED: 4 batches left out' $T/apart/baseline.log || fail "launches that never agree must be said: $(tail -1 $T/apart/baseline.log)"
    planted void "whole_2 passed" && fail "a batch void three times must fail the baseline"
    grep -q 'NOT RECORDED: void three times' $T/void/baseline.log && [ "$(ls $T/void | grep -c '^whole_2\.out\.void')" = 3 ] || fail "a batch void three times must be said and kept: $(tail -1 $T/void/baseline.log)"
    planted first "whole_1 hash" && fail "a kernel the first launch gives no line of must fail the baseline"
    grep -q 'NOT RECORDED.* no line of: hash' $T/first/baseline.log || fail "the kernel missing must be named: $(grep NOT $T/first/baseline.log)"
    planted short "whole_3 hash" && fail "a kernel short of a launch must fail the baseline"
    for name in apart void first short; do [ ! -e $T/$name.txt ] && [ ! -e $T/$name.sha256 ] || fail "$name must leave no baseline file"; done
    rm -rf "${T:?}"
    [ $failures = 0 ] && echo "baseline.sh self-test: passed"
    exit $failures
fi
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
if [ "$level" != 1 ] && [ -z "${BASELINE_LAUNCH:-}" ]; then
    say "NOT STARTED: memory pressure level $level, not 1; RUN ENDED"
    exit 1
fi
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/batch_control.sh"
B=$W/$RUNNER
if [ -z "${BASELINE_LAUNCH:-}" ]; then
    GATE=$(python3 -I "$HERE/installed_gate.py")  # the installed gate (AQ338), else this tree's
    claim=$(python3 -I "$GATE" acquire "baseline.sh: $WHAT" timed 1 $$ "$LOG") || { say "NOT STARTED: the gate failed; RUN ENDED"; exit 1; }
    trap 'python3 -I "$GATE" release "$claim"' EXIT
    cp "$TREE/build/release/bin/$RUNNER" "$B" || exit 1
fi
say "RUN BEGINS the baseline, alone; pressure $level, swap $(sysctl -n vm.swapusage | awk '{print $6}'), free $(vm_stat | awk '/Pages free/ {print $3}'), load $(sysctl -n vm.loadavg)"
cd "$TREE" || exit 1
# One launch under lldb, its output to $1, its start held (held_launch.sh, AQ352: a launch with no process of the
# copy within its bound is ended and launched again once, and a second miss leaves the baseline NOT RECORDED), then any
# process of the copy left behind ended by its path.
launch() {
    local out=$1
    shift
    if [ -n "${BASELINE_LAUNCH:-}" ]; then
        "$BASELINE_LAUNCH" "$out" "$@"
        return
    fi
    if ! bash "$HERE/held_launch.sh" "$LOG" 900 "$out" "$B" "$@"; then
        say "NOT RECORDED: $(basename "$out") did not start twice (AQ352); RUN ENDED"
        exit 1
    fi
    say "$(basename "$out"): $(grep -E 'exited with status|stop reason' "$out" | tail -1); fib_iterative $(tr -d '\r' < "$out" | grep -oE 'fib_iterative\(.*Pyco Script optimized [0-9.]+/[0-9.]+ ms' | grep -oE 'optimized [0-9.]+/[0-9.]+ ms')"
    pkill -9 -f "^$B" 2>/dev/null && say "killed a leftover $B"
}
# One batch until it is clean by itself, its control then a line of `controls`: <its name> <the output its control's
# line is in> <the batch, a function that gives BATCH_OUTPUTS>.
clean_batch() {
    local name=$1 control=$2 run=$3 voids=0 out
    while :; do
        batch_begin "$W/loads"
        $run
        batch_end "$W/loads" "$control"
        [ -n "$BATCH_VOID" ] || { echo "$name $BATCH_MS" >> "$W/controls"; return 0; }
        voids=$((voids + 1))
        for out in "${BATCH_OUTPUTS[@]}"; do mv "$out" "$out.void$voids"; done
        say "void: $(basename "$control" .out): $BATCH_VOID"
        [ $voids -lt 3 ] || { say "NOT RECORDED: void three times (006/05 R9); RUN ENDED"; exit 1; }
        batch_quiet
    done
}
whole() {
    BATCH_OUTPUTS=("$W/whole_$k.out")
    launch "$W/whole_$k.out" --benchmark --against="$AGAINST"
}
# The <alone>th ten of fib_iterative: launches 6 to 15, then 16 to 25.
fib_iterative() {
    BATCH_OUTPUTS=()
    local n
    for ((n = alone * 10 - 4; n <= alone * 10 + 5; n++)); do
        BATCH_OUTPUTS+=("$W/fib_iterative_$n.out")
        launch "$W/fib_iterative_$n.out" --benchmark fib_iterative_is_benchmarked
    done
    launch "$W/fib_iterative_control_$alone.out" --benchmark "${BATCH_CONTROL}_is_benchmarked"
}
# The kernels the runner lists, each of which must have its line.
if [ -n "${BASELINE_LAUNCH:-}" ]; then
    launch "$W/list.out" --list
else
    perl -e 'alarm 60; exec @ARGV' lldb --batch -o "process launch -X false" -k "bt 6" -k "process kill" -k quit -- "$B" --list < /dev/null > "$W/list.out" 2>&1
fi
listed=$(tr -d '\r' < "$W/list.out" | sed -n 's/^ *\([a-z0-9_]*\)_is_benchmarked.*$/\1/p')
[ -n "$listed" ] || { say "NOT STARTED: the runner lists no kernel; RUN ENDED"; exit 1; }
# The copy's first run is no batch's: the control once, untimed.
launch "$W/warm.out" --benchmark "${BATCH_CONTROL}_is_benchmarked"
: > "$W/controls"
k=0
alone=0
said=""
while :; do
    batch_agree "$W/controls"
    [ "$BATCH_SAYS" = "$said" ] || say "left out: ${BATCH_SAYS:-none}"
    said=$BATCH_SAYS
    [ "$BATCH_LEFT" -le 3 ] || { say "NOT RECORDED: $BATCH_LEFT batches left out by their control (006/05 R9); RUN ENDED"; exit 1; }
    wholes=()
    singles=""
    for name in $BATCH_KEPT; do
        case $name in
            whole_*) [ ${#wholes[@]} -ge 5 ] || wholes+=("$W/$name.out");;
            *) singles=${singles:-${name##*_}};;
        esac
    done
    if [ ${#wholes[@]} -lt 5 ]; then
        k=$((k + 1))
        clean_batch whole_$k "$W/whole_$k.out" whole
    elif [ -z "$singles" ]; then
        alone=$((alone + 1))
        clean_batch fib_iterative_$alone "$W/fib_iterative_control_$alone.out" fib_iterative
    else
        break
    fi
done
outputs=("${wholes[@]}")
for ((n = singles * 10 - 4; n <= singles * 10 + 5; n++)); do outputs+=("$W/fib_iterative_$n.out"); done
{
    echo "# A recorded baseline (benchmarks/README.md, \"The newest baseline\"): \`$RUNNER --benchmark"
    echo "# --against=$AGAINST\`, its own output on release, alone on the machine: $WHAT, $(date '+%F')."
    echo "# Each kernel's lines are its median launch's by its optimized least time, of five whole launches, and"
    echo "# fib_iterative's of fifteen, ten of it alone (AQ331, tools/verification/baseline_lines.py); the rest the first's."
    if [ -n "$BATCH_SAYS" ]; then
        echo "# Left out by the control alone, \`$BATCH_CONTROL\` in C++, since the largest group of launches is kept whose controls lie"
        echo "# within 5% of each other: $BATCH_SAYS."
    fi
    echo "# Set a later run beside it: \`--benchmark --against=<this file>\`."
    python3 -I "$HERE/baseline_lines.py" "${outputs[@]}" 2> "$W/judged.txt"
} > "$OUT"
say "judged: $(tr '\n' ';' < "$W/judged.txt")"
# AQ337: recorded only when every launch exited 0, every kernel was judged by five launches and fib_iterative by
# fifteen; else the file is kept aside, never left to be taken for a baseline. AQ657: and every kernel the runner lists
# has its line, since the lines go by the first launch's and one it lacks would be left out unseen.
statuses=$(for out in "${outputs[@]}"; do grep -oE 'exited with status = -?[0-9]+' "$out" | tail -1 | grep -oE -- '-?[0-9]+$' || echo none; done)
clean=$(echo "$statuses" | grep -cx 0)
short=$(grep -E '^judged: ' "$W/judged.txt" | awk '{if (($2 == "fib_iterative" && $4 != 15) || ($2 != "fib_iterative" && $4 != 5)) print $2 "(" $4 ")"}' | tr '\n' ' ')
missing=$(for kernel in $listed; do grep -q "^judged: $kernel by " "$W/judged.txt" || echo "$kernel"; done | tr '\n' ' ')
if [ "$clean" != "${#outputs[@]}" ] || [ -n "$short" ] || [ -n "$missing" ] || ! grep -q '^judged: fib_iterative by 15 ' "$W/judged.txt"; then
    mv "$OUT" "$W/not-recorded.txt"
    say "NOT RECORDED (AQ337): $clean of ${#outputs[@]} launches exited with status 0; kernels judged by other than five, fib_iterative by other than fifteen: ${short:-none}; no line of: ${missing:-none}; the lines kept at $W/not-recorded.txt"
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
