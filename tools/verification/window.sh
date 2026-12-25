#!/bin/bash
# tools/verification/window.sh: a window of every kernel (CLAUDE.md, the amendment of 2026-11-19: a window that judges a
# change to the VM's `_execute` times every kernel), run alone, by kernel and in parts (006/05, from 006-04-3's window,
# whose machine was quiet for half an hour at a time). Each kernel's launches of every runner go in one stretch, five of
# each in turn and fib_iterative's ten more, so every ratio is of figures taken side by side; under `until:` no kernel
# starts that can't end by the part's end, and the same command with a new end goes on with those left.
# It holds the long runs at once (gate.py hold now) and takes one slot of the `timed` group for the part, once nothing
# of ours runs (AQ344 (e): a run that records a number claims at memory pressure level 1 alone, whatever the gate's
# ceiling). A kernel's launches join `<runner>-<k>.out` once it is whole, so a part cut off leaves no half; window.py
# then gives each kernel's median per runner and each runner over the base, the first named, past 1.05 named. The other
# sessions' quiet is asked for by hand first (CLAUDE.md: a run that times things holds the machine alone), and the long
# runs are unheld at the end, however it ends.
# Usage: bash tools/verification/window.sh <scratch directory> [kernels:<file>] [until:<HH:MM>]
#            <base>=<runner>:<tree> <other>=<runner>:<tree>...
#   each runner a path to a benchmark runner, run from its tree's directory (the kernels' sources are read there).
#   <file> holds a kernel a line in the order they go, `<kernel> [<seconds a launch>]`; without it, every kernel
#   the base's runner lists. A kernel's time is estimated by its seconds, 10 when not given, and by the pace of those before.
#        bash tools/verification/window.sh --self-test
#   on stand-in runners: a part ends with one kernel left and no half of it, the next runs it and none twice, a planted
#   slowdown is named, and a runner that is not the one the window began with is refused.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
if [ "${1:-}" = --self-test ]; then
    T=$(mktemp -d "${TMPDIR:-/tmp}/window_sh_self_test_XXXXXX")
    failures=0
    fail() { echo "window.sh self-test: FAILED: $*"; failures=$((failures + 1)); }
    for name in a b; do
        printf '#!/bin/bash\n# %s\n' $name > $T/$name; chmod +x $T/$name
    done
    # A launch of the stand-in: a second for `long`, none for the others, `slow` 1.2 times as long on b.
    cat > $T/launch <<'STAND'
#!/bin/bash
kernel=${4%_is_benchmarked}; value=10.00
[ "$1" = b ] && [ $kernel = slow ] && value=12.00
[ $kernel = long ] && sleep 1
echo "$1 $kernel" >> "$(dirname "$0")/launched"
echo "pyco-script-benchmark-tests: $kernel(1): C++ 1.00 ms, Pyco Script optimized $value/11.00 ms" > "$2"
STAND
    chmod +x $T/launch
    printf 'quick 0\nlong 60\nslow 0\n' > $T/kernels
    end=$(date -v+3M '+%H:%M')
    export WINDOW_LAUNCH=$T/launch
    bash "$HERE/window.sh" $T/w kernels:$T/kernels until:$end a=$T/a:$T b=$T/b:$T > /dev/null 2>&1
    [ -e $T/w/parts/quick.whole ] && [ -e $T/w/parts/slow.whole ] && [ ! -e $T/w/parts/long.whole ] || fail "a part must run the kernels that fit and leave the one that doesn't: $(ls $T/w/parts 2>/dev/null | tr '\n' ' ')"
    grep -q ' long' $T/launched && fail "a kernel that can't end by the part's end must not start"
    grep -qE '^slow: .*b/a 1\.200' $T/w/window.txt && grep -qE 'uncompared: slow \(b/a 1\.200\)$' $T/w/window.txt || fail "the planted slowdown must be named: $(tail -1 $T/w/window.txt)"
    bash "$HERE/window.sh" $T/w kernels:$T/kernels a=$T/a:$T b=$T/b:$T > /dev/null 2>&1
    [ "$(grep -c ' long' $T/launched)" = 10 ] && [ "$(grep -c ' quick' $T/launched)" = 10 ] || fail "the next part must run the kernel left, five of each runner, and none again: $(sort $T/launched | uniq -c | tr '\n' ';')"
    grep -q '^3 kernels; ' $T/w/window.txt || fail "the parts must read as one window: $(tail -1 $T/w/window.txt)"
    echo '# changed' >> $T/b
    bash "$HERE/window.sh" $T/w kernels:$T/kernels a=$T/a:$T b=$T/b:$T > /dev/null 2>&1 && fail "a runner that is not the one the window began with must be refused"
    rm -rf "${T:?}"
    [ $failures = 0 ] && echo "window.sh self-test: passed"
    exit $failures
fi
mkdir -p "$1/parts" || exit 1
W=$(cd "$1" && pwd)
shift
LIST=""
END=""
while :; do
    case "${1:-}" in
        kernels:*) LIST=${1#kernels:}; shift;;
        until:*) END=${1#until:}; shift;;
        *) break;;
    esac
done
L=$W/window.log
say() { echo "$(date '+%F %T') $*" >> "$L"; }
names=()
for given in "$@"; do
    name=${given%%=*}
    rest=${given#*=}
    runner=${rest%%:*}
    tree=${rest#*:}
    [ -x "$runner" ] && [ -d "$tree" ] || { echo "window: $given names no runner and tree"; exit 1; }
    [ -e "$W/runner-$name" ] || cp "$runner" "$W/runner-$name" || exit 1
    cmp -s "$runner" "$W/runner-$name" || { say "NOT STARTED: $name's runner is not the one the window began with"; echo "window: $name's runner is not the one the window began with"; exit 1; }
    echo "$tree" > "$W/tree-$name"
    names+=("$name")
done
[ ${#names[@]} -ge 2 ] || { echo "window: a base and at least one runner"; exit 1; }
if [ ! -s "$W/kernels.list" ]; then
    if [ -n "$LIST" ]; then
        cp "$LIST" "$W/kernels.list" || exit 1
    else
        perl -e 'alarm 60; exec @ARGV' lldb --batch -o "process launch -X false" -k "bt 6" -k quit -- "$W/runner-${names[0]}" --list < /dev/null 2>&1 | tr -d '\r' | sed -n 's/^ *\([a-z0-9_]*\)_is_benchmarked$/\1/p' > "$W/kernels.list"
    fi
fi
[ -s "$W/kernels.list" ] || { echo "window: no kernel to run"; exit 1; }
end=""
if [ -n "$END" ]; then
    end=$(date -j -f '%Y-%m-%d %H:%M:%S' "$(date '+%Y-%m-%d') $END:00" +%s) || exit 1
    # An end earlier in the day than now is tomorrow's.
    [ "$end" -gt "$(date +%s)" ] || end=$((end + 86400))
fi
say "RUN BEGINS: a window by kernel, ${names[*]} (the base ${names[0]})${END:+, a part to $END}; level $(sysctl -n kern.memorystatus_vm_pressure_level), $(sysctl -n vm.swapusage), load $(sysctl -n vm.loadavg)"
GATE=""
claim=""
trap '[ -n "$GATE" ] && python3 -I "$GATE" unhold >> "$L" 2>&1; [ -n "$claim" ] && python3 -I "$GATE" release "$claim"; say "RUN ENDED: $(ls "$W/parts" | grep -c "\.whole$") of $(grep -c . "$W/kernels.list") kernels whole"' EXIT
if [ -z "${WINDOW_LAUNCH:-}" ]; then
    GATE=$(python3 -I "$HERE/installed_gate.py")
    python3 -I "$GATE" hold now >> "$L" 2>&1
    until [ "$(python3 -I "$GATE" used 2>/dev/null | head -1 | cut -d: -f1)" = 0 ]; do sleep 5; done
    claim=$(python3 -I "$GATE" acquire "the window (${names[*]})" timed 1 $$ "$L") || { say "NOT STARTED: the gate failed"; exit 1; }
    for name in "${names[@]}"; do
        say "runner $name: $(shasum -a 256 "$W/runner-$name" | cut -c1-16); _execute at $(nm "$W/runner-$name" | grep -E ' t .*vmL8_executeEPNS0_9context_tEPKNS_8bytecode9program_tEPy$' | cut -d' ' -f1)"
    done
fi
# One launch, its start held (held_launch.sh, AQ352: a launch with no process of the runner within its bound is ended
# and launched again once, and a second miss leaves the window NOT RECORDED).
launch() {
    local name=$1 out=$2
    shift 2
    if [ -n "${WINDOW_LAUNCH:-}" ]; then
        "$WINDOW_LAUNCH" "$name" "$out" "$@"
        return
    fi
    if ! (cd "$(cat "$W/tree-$name")" && bash "$HERE/held_launch.sh" "$L" 1200 "$out" "$W/runner-$name" "$@"); then
        say "NOT RECORDED: $(basename "$out") did not start twice (AQ352)"
        exit 1
    fi
    pkill -9 -f "^$W/runner-$name( |$)" 2>/dev/null && say "killed a leftover $name runner"
    tr -d '\r' < "$out" | grep -qE 'exited with status = 0 ' || say "NOT CLEAN: $(basename "$out"): $(tr -d '\r' < "$out" | grep -E 'exited with status|stop reason|FAIL' | tail -1 | cut -c1-160)"
}
# A kernel's launches take its estimated seconds times `factor` and a second each: 1.5 until a kernel has shown the
# pace, then the greatest seen.
factor=$(cat "$W/factor" 2>/dev/null || echo 1.5)
while read -r kernel seconds <&3; do
    [ -n "$kernel" ] && [ ! -e "$W/parts/$kernel.whole" ] || continue
    seconds=${seconds:-10}
    rounds=5
    [ "$kernel" = fib_iterative ] && rounds=15
    launches=$((rounds * ${#names[@]}))
    if [ -n "$end" ]; then
        need=$(awk -v s="$seconds" -v n=$launches -v f="$factor" 'BEGIN {printf "%d", (s * f + 1) * n + 1}')
        [ $(($(date +%s) + need)) -le "$end" ] || { say "$kernel: left, since its $need s would pass $END"; continue; }
    fi
    begun=$(date +%s)
    rm -f "$W/parts/$kernel"-*
    for ((k = 1; k <= rounds; k++)); do
        for name in "${names[@]}"; do
            launch "$name" "$W/parts/$kernel-$name-$k.out" --benchmark "${kernel}_is_benchmarked"
        done
    done
    for ((k = 1; k <= rounds; k++)); do
        for name in "${names[@]}"; do
            if [ $k -le 5 ]; then cat "$W/parts/$kernel-$name-$k.out" >> "$W/$name-$k.out"; else cp "$W/parts/$kernel-$name-$k.out" "$W/$name-fib-$k.out"; fi
        done
    done
    touch "$W/parts/$kernel.whole"
    took=$(($(date +%s) - begun))
    factor=$(awk -v t=$took -v s="$seconds" -v n=$launches -v seen="$(cat "$W/factor" 2>/dev/null || echo 1)" 'BEGIN {g = s > 0 ? (t / n - 1) / s : seen; if (g < seen) g = seen; if (g < 1) g = 1; printf "%.3f", g}')
    echo "$factor" > "$W/factor"
    say "$kernel whole: $took s, $launches launches; load $(sysctl -n vm.loadavg | awk '{print $2}'), level $(sysctl -n kern.memorystatus_vm_pressure_level)"
done 3< "$W/kernels.list"
python3 -I "$HERE/window.py" "$W" "${names[@]}" > "$W/window.txt" 2>&1
say "the window: $(tail -1 "$W/window.txt")"
