#!/bin/bash
# tools/verification/window.sh: a window of every kernel (CLAUDE.md, the amendment of 2026-11-19: a window that judges a
# change to the VM's `_execute` times every kernel), run alone, by kernel and in parts (006/05, from 006-04-3's window,
# whose machine was quiet for half an hour at a time). Each kernel's launches of every runner go in one stretch, five of
# each in turn and fib_iterative's ten more, so every ratio is of figures taken side by side; under `until:` no kernel
# starts that can't end by the part's end, and the same command with a new end goes on with those left. A kernel's
# launches are a batch, with one of the control's after them (batch_control.sh): a batch void by itself is kept in
# `void/` and runs again. Of the others the largest group whose controls lie within 5% of each other is kept, and the
# kernels of those left out run again after the rest; one left out stays in `batches/` and stands again when later ones
# agree with it. A kernel with no figure after three batches is left: the window's last line is then NOT HELD, naming
# it, and it exits 1. Each runner runs the control once, untimed, before a part's first batch.
# A batch the load has voided ends there (2026-12-25: one ran on 11 minutes past its first sample over the bound), and
# under `until:` a batch waits for a quiet machine as long as the part lasts and the load's voids aren't counted.
# It holds the long runs at once (gate.py hold now) and takes one slot of the `timed` group for the part, once nothing
# of ours runs (AQ344 (e): a run that records a number claims at memory pressure level 1 alone, whatever the gate's
# ceiling). At a part's end the launches of each kernel's kept batch make `<runner>-<k>.out`, so a part cut off leaves
# no half; window.py then gives each kernel's median per runner and each runner over the base, the first named, past
# 1.05 named. The other sessions' quiet is asked for by hand first (CLAUDE.md: a run that times things holds the machine
# alone), and the long runs are unheld at the end, however it ends.
# Usage: bash tools/verification/window.sh <scratch directory> [kernels:<file>] [until:<HH:MM>]
#            <base>=<runner>:<tree> <other>=<runner>:<tree>...
#   each runner a path to a benchmark runner, run from its tree's directory (the kernels' sources are read there).
#   <file> holds a kernel a line in the order they go, `<kernel> [<seconds a launch>]`; without it, every kernel
#   the base's runner lists. A kernel's time is estimated by its seconds, 10 when not given, and by the pace of those
#   before.
#        bash tools/verification/window.sh --self-test
#   on stand-in runners: a part ends with one kernel left and no half of it, the next runs it and none twice, a planted
#   slowdown is named, and a runner that is not the one the window began with is refused; batches disturbed by a load, a
#   wait, a control and every time; an odd first batch, whose kernel alone runs again; and a part past bursts of load.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/batch_control.sh"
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
    printf '#!/bin/bash\necho 1.00\n' > $T/calm; chmod +x $T/calm
    export WINDOW_LAUNCH=$T/launch BATCH_LOADS=$T/calm BATCH_APART=1
    bash "$HERE/window.sh" $T/w kernels:$T/kernels until:$end a=$T/a:$T b=$T/b:$T > /dev/null 2>&1
    [ -e $T/w/parts/quick.whole ] && [ -e $T/w/parts/slow.whole ] && [ ! -e $T/w/parts/long.whole ] || fail "a part must run the kernels that fit and leave the one that doesn't: $(ls $T/w/parts 2>/dev/null | tr '\n' ' ')"
    grep -q ' long' $T/launched && fail "a kernel that can't end by the part's end must not start"
    grep -qE '^slow: .*b/a 1\.200' $T/w/window.txt && grep -qE 'uncompared: slow \(b/a 1\.200\)$' $T/w/window.txt || fail "the planted slowdown must be named: $(tail -1 $T/w/window.txt)"
    bash "$HERE/window.sh" $T/w kernels:$T/kernels a=$T/a:$T b=$T/b:$T > /dev/null 2>&1
    [ "$(grep -c ' long' $T/launched)" = 10 ] && [ "$(grep -c ' quick' $T/launched)" = 10 ] || fail "the next part must run the kernel left, five of each runner, and none again: $(sort $T/launched | uniq -c | tr '\n' ';')"
    grep -q '^3 kernels; ' $T/w/window.txt || fail "the parts must read as one window: $(tail -1 $T/w/window.txt)"
    echo '# changed' >> $T/b
    bash "$HERE/window.sh" $T/w kernels:$T/kernels a=$T/a:$T b=$T/b:$T > /dev/null 2>&1 && fail "a runner that is not the one the window began with must be refused"
    # Batches the machine disturbed: a load past 10 during one, a control 20% off after one, and one void every time.
    cat > $T/disturbed <<'STAND'
#!/bin/bash
T=$(dirname "$0"); kernel=${4%_is_benchmarked}; plain=1.00; wait=0
echo "$1 $kernel" >> $T/disturbed.launched
[ $kernel = loaded ] && [ ! -e $T/once.load ] && touch $T/once.load && echo 12.50 > $T/load
[ $kernel = drifts ] && [ ! -e $T/once.control ] && touch $T/once.control && echo 1.20 > $T/plain
[ $kernel = never ] && echo 1.20 > $T/plain
[ $kernel = waits ] && [ ! -e $T/once.wait ] && touch $T/once.wait && wait=300
[ $kernel = passed ] && [ -e $T/plain ] && plain=$(cat $T/plain) && rm $T/plain
echo "pyco-script-benchmark-tests: waited $wait s for a quiet machine, load 5.00" > "$2"
echo "pyco-script-benchmark-tests: $kernel(1): C++ $plain/1.10 ms, Pyco Script optimized 10.00/11.00 ms" >> "$2"
STAND
    printf '#!/bin/bash\nT=$(dirname "$0"); cat $T/load 2>/dev/null || echo 1.00; rm -f $T/load\n' > $T/loads
    chmod +x $T/disturbed $T/loads
    printf 'steady 0\nloaded 0\nwaits 0\ndrifts 0\nnever 0\nafter 0\n' > $T/kernels-disturbed
    WINDOW_LAUNCH=$T/disturbed BATCH_LOADS=$T/loads BATCH_APART=1 bash "$HERE/window.sh" $T/v kernels:$T/kernels-disturbed a=$T/a:$T b=$T/b:$T > /dev/null 2>&1 && fail "a window with a kernel left must fail"
    [ "$(tail -1 $T/v/window.txt)" = "NOT HELD: left, void three times, and no figure given: never" ] || fail "the window's last line must name the kernel left: $(tail -1 $T/v/window.txt)"
    [ "$(ls $T/v/parts | grep '\.whole$' | tr '\n' ' ')" = "after.whole drifts.whole loaded.whole steady.whole waits.whole " ] || fail "every kernel but the one void each time must end whole: $(ls $T/v/parts | grep whole | tr '\n' ' ')"
    grep -q 'loaded void: a load sample past 10 (12.50)$' $T/v/window.log && grep -q 'left out by their control: drifts\.1 1\.20; the control of those kept 1\.00 to 1\.00 ms$' $T/v/window.log || fail "a void batch must be said with its reason: $(grep -E 'void|left out' $T/v/window.log)"
    grep -q 'waits void: waits-a-1 waited 300 s for a quiet machine$' $T/v/window.log || fail "a launch that waited its whole time must void its batch: $(grep void $T/v/window.log)"
    grep -q 'never: left, void three times$' $T/v/window.log || fail "a kernel void three times must be left: $(tail -3 $T/v/window.log)"
    counts=$(for kernel in steady loaded waits drifts never after passed; do echo "$kernel $(grep -c " $kernel$" $T/disturbed.launched)"; done | tr '\n' ' ')
    [ "$counts" = "steady 10 loaded 11 waits 11 drifts 20 never 30 after 10 passed 11 " ] || fail "only a void batch may run again, one the load voids ended at once, a control to each other and one a runner first: $counts"
    [ "$(cat $T/v/a-1.out | grep -c ': loaded(')" = 1 ] && ! grep -q ': never(' $T/v/a-1.out || fail "a void batch's launches must not join the window's"
    # The next part, on a machine that lets it be, ends the kernel left, and the window holds; under a load that stays,
    # none does.
    printf '#!/bin/bash\n[ "${4%%_is_benchmarked}" != never ] || set -- "$1" "$2" "$3" quiet\n"$(dirname "$0")/launch" "$@"\nsed -i "" "s/quiet(1)/never(1)/" "$2"\n' > $T/lets; chmod +x $T/lets
    WINDOW_LAUNCH=$T/lets bash "$HERE/window.sh" $T/v kernels:$T/kernels-disturbed a=$T/a:$T b=$T/b:$T > /dev/null 2>&1 || fail "the window must hold once the kernel left is whole: $(tail -1 $T/v/window.txt)"
    [ -e $T/v/parts/never.whole ] && ! grep -q 'NOT HELD' $T/v/window.txt || fail "a kernel left and then whole must not be named"
    printf '#!/bin/bash\necho 12.00\n' > $T/busy; chmod +x $T/busy
    printf 'steady 0\nafter 0\n' > $T/kernels-busy
    BATCH_LOADS=$T/busy BATCH_APART=0.2 bash "$HERE/window.sh" $T/u kernels:$T/kernels-busy a=$T/a:$T b=$T/b:$T > /dev/null 2>&1
    [ "$(tail -1 $T/u/window.txt)" = "NOT HELD: left, void three times, and no figure given: after steady" ] && [ ! -s $T/u/a-1.out ] || fail "under a load that stays every kernel must be left with no figure: $(tail -1 $T/u/window.txt)"
    # An odd first batch, by its control's figure in the order the controls run (the first two untimed): the second is
    # left out beside it, the third agrees with the second, which stands again, and the first's kernel alone runs again.
    printf '1.00\n1.00\n1.00\n1.20\n1.21\n1.20\n' > $T/figures; printf 'one 0\ntwo 0\nthree 0\n' > $T/kernels-odd
    cat > $T/planned <<'STAND'
#!/bin/bash
T=$(dirname "$0"); kernel=${4%_is_benchmarked}; plain=1.00; echo "$kernel" >> $T/planned.launched
[ $kernel = passed ] && plain=$(sed -n "$(grep -c '^passed$' $T/planned.launched)p" $T/figures)
echo "pyco-script-benchmark-tests: $kernel(1): C++ $plain/1.10 ms, Pyco Script optimized $(($(grep -c "^$kernel$" $T/planned.launched) / 11 + 10)).00/19.00 ms" > "$2"
STAND
    chmod +x $T/planned
    WINDOW_LAUNCH=$T/planned bash "$HERE/window.sh" $T/o kernels:$T/kernels-odd a=$T/a:$T b=$T/b:$T > /dev/null 2>&1 || fail "a window whose first batch is odd must hold: $(tail -2 $T/o/window.log)"
    [ "$(grep -v passed $T/planned.launched | uniq -c | tr -s ' \n' ' ')" = " 10 one 10 two 10 three 10 one " ] || fail "only the odd batch's kernel may run again, after the rest: $(uniq -c $T/planned.launched | tr -s ' \n' ' ')"
    grep -q 'left out by their control: one\.1 1\.00; the control of those kept 1\.20 to 1\.21 ms$' $T/o/window.log && [ "$(cat $T/o/a-[1-5].out | grep -c 'one(')" = 5 ] && grep -q 'one(.*optimized 11\.00/' $T/o/a-1.out || fail "the odd batch must be named and its launches out of the window's: $(grep 'left out' $T/o/window.log; cat $T/o/a-1.out)"
    # In a part with an end the machine is waited on and the load's voids aren't counted: past three batches lost, then
    # a whole one.
    printf '#!/bin/bash\nT=$(dirname "$0"); n=$(cat $T/turns 2>/dev/null || echo 0); echo $((n + 1)) > $T/turns; [ $((n %% 3)) = 2 ] && [ $n -lt 24 ] && echo 12.00 || echo 1.00\n' > $T/bursts; chmod +x $T/bursts
    printf 'steady 0\n' > $T/kernels-bursts
    BATCH_LOADS=$T/bursts BATCH_APART=1 bash "$HERE/window.sh" $T/t kernels:$T/kernels-bursts until:$end a=$T/a:$T b=$T/b:$T > /dev/null 2>&1 || fail "a part must outlast the load's bursts: $(tail -2 $T/t/window.log)"
    [ "$(grep -c 'steady void: a load sample past 10' $T/t/window.log)" -gt 3 ] && [ -e $T/t/parts/steady.whole ] || fail "the load's voids must not be counted in a part with an end: $(grep steady $T/t/window.log | tr '\n' ';')"
    rm -rf "${T:?}"
    [ $failures = 0 ] && echo "window.sh self-test: passed"
    exit $failures
fi
mkdir -p "$1/parts" "$1/batches" "$1/void" || exit 1
W=$(cd "$1" && pwd)
# A window begun when a batch was judged against the first clean one (before 006-05-3) holds no batch to group.
[ ! -e "$W/control" ] || { echo "window: $W was begun by an earlier window.sh"; exit 1; }
touch "$W/controls"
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
        perl -e 'alarm 60; exec @ARGV' lldb --batch -o "process launch -X false" -k "bt 6" -k "process kill" -k quit -- "$W/runner-${names[0]}" --list < /dev/null 2>&1 | tr -d '\r' | sed -n 's/^ *\([a-z0-9_]*\)_is_benchmarked$/\1/p' > "$W/kernels.list"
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
# Which kernels are whole, by the group of the batches run so far: parts/<kernel>.whole holds its batch's name.
said=""
settle() {
    local kernel other batch
    batch_agree "$W/controls"
    [ "$BATCH_SAYS" = "$said" ] || say "left out by their control: ${BATCH_SAYS:-none}"
    said=$BATCH_SAYS
    while read -r kernel other; do
        [ -n "$kernel" ] || continue
        for batch in $BATCH_KEPT; do
            [ "${batch%.*}" = "$kernel" ] || continue
            echo "$batch" > "$W/parts/$kernel.whole"
            rm -f "${W:?}/parts/$kernel.left"
            continue 2
        done
        rm -f "${W:?}/parts/$kernel.whole"
    done < "$W/kernels.list"
}
settle
for name in "${names[@]}"; do launch "$name" "$W/parts/warm-$name.out" --benchmark "${BATCH_CONTROL}_is_benchmarked"; done
# A kernel's launches take its estimated seconds times `factor` and a second each: 1.5 until a kernel has shown the
# pace, then the greatest seen.
factor=$(cat "$W/factor" 2>/dev/null || echo 1.5)
tried=" "       # each batch of this part that ended, by its kernel
passed_over=" "
# The kernels in their order, then those whose batches are left out, until none can run.
for ((ran = 1; ran;)); do
    ran=0
    while read -r kernel seconds <&3; do
        [ -n "$kernel" ] && [ ! -e "$W/parts/$kernel.whole" ] || continue
        seconds=${seconds:-10}
        rounds=5
        [ "$kernel" = fib_iterative ] && rounds=15
        launches=$((rounds * ${#names[@]}))
        while [ "$(echo "$tried" | tr ' ' '\n' | grep -cx "$kernel")" -lt 3 ]; do
            if [ -n "$end" ]; then
                batch_quiet "$end"
                # The control's launch takes about 7 s.
                need=$(awk -v s="$seconds" -v n=$launches -v f="$factor" 'BEGIN {printf "%d", (s * f + 1) * n + 7 * f + 2}')
                if [ $(($(date +%s) + need)) -gt "$end" ]; then
                    [[ $passed_over == *" $kernel "* ]] || say "$kernel: left, since its $need s would pass $END"
                    passed_over="$passed_over$kernel "
                    continue 2
                fi
            fi
            begun=$(date +%s)
            rm -f "${W:?}/parts/$kernel.left"
            at=1
            while [ -e "$W/batches/$kernel.$at" ] || [ -e "$W/void/$kernel.$at" ]; do at=$((at + 1)); done
            batch=$W/batches/$kernel.$at
            mkdir "$batch" || exit 1
            batch_begin "$batch/loads"
            for ((k = 1; k <= rounds; k++)); do
                for name in "${names[@]}"; do
                    launch "$name" "$batch/$kernel-$name-$k.out" --benchmark "${kernel}_is_benchmarked"
                    if batch_lost "$batch/loads" "$batch/$kernel-$name-$k.out"; then break 2; fi
                done
            done
            # The pace is the launches' own: what a runner waited for a quiet machine is taken out.
            waited=$(cat "$batch/$kernel"-*.out | tr -d '\r' | sed -nE 's/^.*: waited ([0-9]+) s for a quiet machine.*$/\1/p' | awk '{s += $1} END {print s + 0}')
            took=$(($(date +%s) - begun - waited))
            if [ $k -gt $rounds ]; then launch "${names[0]}" "$batch/control.out" --benchmark "${BATCH_CONTROL}_is_benchmarked"; fi
            batch_end "$batch/loads" "$batch/control.out"
            if [ -n "$BATCH_VOID" ]; then
                mv "$batch" "$W/void/"
                say "$kernel void: $BATCH_VOID"
                if [ -n "$end" ] && [ -n "$BATCH_BUSY" ]; then continue; fi
                tried="$tried$kernel "
                batch_quiet
                continue
            fi
            echo "$kernel.$at $BATCH_MS" >> "$W/controls"
            tried="$tried$kernel "
            ran=1
            settle
            factor=$(awk -v t=$took -v s="$seconds" -v n=$launches -v seen="$(cat "$W/factor" 2>/dev/null || echo 1)" 'BEGIN {g = s > 0 ? (t / n - 1) / s : seen; if (g < seen) g = seen; if (g < 1) g = 1; printf "%.3f", g}')
            echo "$factor" > "$W/factor"
            say "$kernel $([ -e "$W/parts/$kernel.whole" ] && echo whole || echo "left out"): $took s, $launches launches; load $(sysctl -n vm.loadavg | awk '{print $2}'), level $(sysctl -n kern.memorystatus_vm_pressure_level)"
            continue 2
        done
        [ -e "$W/parts/$kernel.left" ] || say "$kernel: left, void three times"
        touch "$W/parts/$kernel.left"
    done 3< "$W/kernels.list"
done
# The window's figures, made again from the batches kept.
for name in "${names[@]}"; do
    for k in 1 2 3 4 5; do : > "$W/$name-$k.out"; done
    while read -r kernel seconds <&3; do
        [ -n "$kernel" ] && [ -e "$W/parts/$kernel.whole" ] || continue
        for out in "$W/batches/$(cat "$W/parts/$kernel.whole")/$kernel-$name"-*.out; do
            k=${out##*-}
            k=${k%.out}
            if [ $k -le 5 ]; then cat "$out" >> "$W/$name-$k.out"; else cp "$out" "$W/$name-fib-$k.out"; fi
        done
    done 3< "$W/kernels.list"
done
python3 -I "$HERE/window.py" "$W" "${names[@]}" > "$W/window.txt" 2>&1
# Its own mark stands until the kernel is whole, so a later part that never reaches it doesn't pass it over.
left=$(for mark in "$W/parts/"*.left; do [ -e "$mark" ] && basename "$mark" .left; done | tr '\n' ' ')
[ -z "$left" ] || echo "NOT HELD: left, void three times, and no figure given: ${left% }" >> "$W/window.txt"
say "the window: $(tail -1 "$W/window.txt")"
[ -z "$left" ]
