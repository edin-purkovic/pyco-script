#!/bin/bash
# tools/verification/window.sh: a window of every kernel (CLAUDE.md, the amendment of 2026-11-19: a window that judges a
# change to the VM's `_execute` times every kernel), run alone, as AQ340's was. It holds the long runs at once
# (gate.py hold now) and waits until nothing of ours runs, then takes one slot of the `timed` group for the whole window
# (AQ344 (e): a run that records a number claims at memory pressure level 1 alone, whatever the gate's ceiling). Each
# runner, a copy of its release benchmark runner, gives five whole launches in turn with the others, then
# fib_iterative ten more each; window.py gives each kernel's median per runner and each runner over the base, the first
# named, past 1.05 named. The other sessions' quiet is asked for by hand first (CLAUDE.md: a run that times things holds
# the machine alone), and the long runs are unheld at the end, however it ends.
# Usage: bash tools/verification/window.sh <scratch directory> <base>=<runner>:<tree> <other>=<runner>:<tree>...
#   each runner a path to a benchmark runner, run from its tree's directory (the kernels' sources are read there).
set -u
mkdir -p "$1" || exit 1
W=$(cd "$1" && pwd)
shift
HERE=$(cd "$(dirname "$0")" && pwd)
GATE=$(python3 -I "$HERE/installed_gate.py")
L=$W/window.log
say() { echo "$(date '+%F %T') $*" >> "$L"; }
names=()
for given in "$@"; do
    name=${given%%=*}
    rest=${given#*=}
    runner=${rest%%:*}
    tree=${rest#*:}
    [ -x "$runner" ] && [ -d "$tree" ] || { echo "window: $given names no runner and tree"; exit 1; }
    cp "$runner" "$W/runner-$name" || exit 1
    echo "$tree" > "$W/tree-$name"
    names+=("$name")
done
[ ${#names[@]} -ge 2 ] || { echo "window: a base and at least one runner"; exit 1; }
say "RUN BEGINS: a window of every kernel, ${names[*]} (the base ${names[0]}); level $(sysctl -n kern.memorystatus_vm_pressure_level), $(sysctl -n vm.swapusage), load $(sysctl -n vm.loadavg)"
trap 'python3 -I "$GATE" unhold >> "$L" 2>&1; [ -n "${claim:-}" ] && python3 -I "$GATE" release "$claim"; say "unheld; RUN ENDED"' EXIT
python3 -I "$GATE" hold now >> "$L" 2>&1
until [ "$(python3 -I "$GATE" used 2>/dev/null | head -1 | cut -d: -f1)" = 0 ]; do sleep 5; done
claim=$(python3 -I "$GATE" acquire "the window (${names[*]})" timed 1 $$ "$L") || { say "NOT STARTED: the gate failed"; exit 1; }
for name in "${names[@]}"; do
    say "runner $name: $(shasum -a 256 "$W/runner-$name" | cut -c1-16); _execute at $(nm "$W/runner-$name" | grep -E ' t .*vmL8_executeEPNS0_9context_tEPKNS_8bytecode9program_tEPy$' | cut -d' ' -f1)"
done
# One launch, its start held (held_launch.sh, AQ352: a launch with no process of the runner within its bound is ended
# and launched again once, and a second miss leaves the window NOT RECORDED).
launch() {
    local name=$1 out=$2
    shift 2
    if ! (cd "$(cat "$W/tree-$name")" && bash "$HERE/held_launch.sh" "$L" 1200 "$out" "$W/runner-$name" "$@"); then
        say "NOT RECORDED: $(basename "$out") did not start twice (AQ352)"
        exit 1
    fi
    pkill -9 -f "^$W/runner-$name" 2>/dev/null && say "killed a leftover $name runner"
    say "$(basename "$out"): $(tr -d '\r' < "$out" | grep -E 'exited with status|stop reason' | tail -1); load $(sysctl -n vm.loadavg)"
}
for k in 1 2 3 4 5; do
    for name in "${names[@]}"; do
        launch "$name" "$W/$name-$k.out" --benchmark
    done
done
for k in 6 7 8 9 10 11 12 13 14 15; do
    for name in "${names[@]}"; do
        launch "$name" "$W/$name-fib-$k.out" --benchmark fib_iterative_is_benchmarked
    done
done
python3 -I "$HERE/window.py" "$W" "${names[@]}" > "$W/window.txt" 2>&1
say "the window: $(tail -1 "$W/window.txt")"
