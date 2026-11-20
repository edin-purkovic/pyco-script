#!/bin/bash
# tools/verification/long_start.sh: a commit's long fuzzes, started whole (AQ284): a `git archive` copy of the commit
# at carry's fixed root (`carry.py root`, AQ76), its sanitize, release and fuzz presets configured and built through the
# gate in a group of their own, `long-build` at 1 (AQ298: never `dev`'s slot), then long_fuzzes.py in that copy with the
# arguments given. Its log, `<scratch>/start.log`, has a timestamped line a step, `FAILED: <step> exit N` for any step
# that does not end 0, the driver's included when it ends before its first process (005-08-1: a start padded its root
# by hand, the driver refused it at once, and the log ended "RUN ENDED" with nothing run), and `RUN ENDED` last. A
# failed copy or build stops the run there. The driver's own log is `<scratch>/long/start.log`.
# Start it detached from the session (CLAUDE.md, 2026-11-15), e.g.
#   perl -MPOSIX -e 'POSIX::setsid(); exec @ARGV' bash tools/verification/long_start.sh 47967a8 $S/l082c \
#       standing release long scale:3 limit:1 > /dev/null 2>&1 &
# Usage: bash tools/verification/long_start.sh <commit> <scratch directory> [long_fuzzes.py arguments...], or
# `--self-test`: a planted repository whose build fails, then one whose driver exits 1 at once, each log FAILED.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
R=$(cd "$HERE/../.." && pwd)

if [ "${1:-}" = --self-test ]; then
    work=$(mktemp -d -t long_start_self_test)
    failures=0
    # A repository of these tools, a CMake project with the three presets, and a driver that exits 1 at once; the
    # build fails when `fail` is given.
    plant() {
        local repository=$1 fail=$2
        mkdir -p "$repository/tools/verification"
        cp "$HERE"/{long_start.sh,gated.sh,gate.py,installed_gate.py,carry.py,compare_code.py} "$repository/tools/verification/"
        printf 'import sys\nsys.exit(1)\n' > "$repository/tools/verification/long_fuzzes.py"
        printf '{"version": 3, "configurePresets": [%s]}\n' \
            '{"name": "sanitize", "binaryDir": "${sourceDir}/build/sanitize"}, {"name": "release", "binaryDir": "${sourceDir}/build/release"}, {"name": "fuzz", "binaryDir": "${sourceDir}/build/fuzz"}' \
            > "$repository/CMakePresets.json"
        { echo 'cmake_minimum_required(VERSION 3.20)'; echo 'project(planted NONE)'
          [ "$fail" = fail ] && echo 'add_custom_target(planted_failure ALL COMMAND false)'; } > "$repository/CMakeLists.txt"
        git -C "$repository" init -q && git -C "$repository" add -A && git -C "$repository" -c user.name=t -c user.email=t@t commit -qm planted
    }
    export PYCO_SCRIPT_GATE=$work/gate PYCO_SCRIPT_GATE_ROOTS=$work PYCO_SCRIPT_GATE_TOTAL=2
    mkdir -p "$PYCO_SCRIPT_GATE"
    # A reading two minutes old, so the planted gate's first claim does not wait a fresh gate's minute.
    echo "$(( $(date +%s) - 120 )) 1 999999.00" > "$PYCO_SCRIPT_GATE/readings.txt"
    for shape in fail driver; do
        plant "$work/$shape" "$shape"
        perl -e 'alarm 300; exec @ARGV' bash "$work/$shape/tools/verification/long_start.sh" HEAD "$work/scratch_$shape" < /dev/null > /dev/null 2>&1
        log=$work/scratch_$shape/start.log
        case $shape in
            fail) wanted='FAILED: sanitize build exit' ;;
            driver) wanted='FAILED: long_fuzzes.py exit 1' ;;
        esac
        if ! grep -q "$wanted" "$log" || [ "$(tail -1 "$log" | grep -c 'RUN ENDED')" != 1 ]; then
            echo "long_start self-test: FAILED: the $shape shape's log must hold '$wanted' and end RUN ENDED:"
            cat "$log" 2>/dev/null
            failures=$((failures + 1))
        fi
        if [ $shape = fail ] && grep -q 'long_fuzzes.py' "$log"; then
            echo "long_start self-test: FAILED: a failed build must stop the run before the driver"
            failures=$((failures + 1))
        fi
    done
    rm -rf "${work:?}"
    [ $failures = 0 ] && echo "long_start self-test: passed" || echo "long_start self-test: $failures failed"
    [ $failures = 0 ]
    exit
fi

COMMIT=${1:?a commit}
C=${2:?a scratch directory}
shift 2
mkdir -p "$C" || exit 1
C=$(cd "$C" && pwd)
L=$C/start.log
say() { echo "$(date '+%F %T') $*" >> "$L"; }
end() { say "RUN ENDED"; exit "$1"; }
say "RUN BEGINS: $COMMIT's long fuzzes ($*); level $(sysctl -n kern.memorystatus_vm_pressure_level), $(sysctl -n vm.swapusage)"
T=$(python3 -I "$R/tools/verification/carry.py" root "$C" tree) || { say "FAILED: carry.py root exit $?"; end 1; }
rm -rf "${T:?}"
mkdir -p "$T"
if ! git -C "$R" archive "$COMMIT" | tar -x -C "$T"; then
    say "FAILED: git archive $COMMIT exit 1"
    end 1
fi
say "the copy: $(find "$T" -type f | wc -l | tr -d ' ') files from git archive $COMMIT at $T"
for preset in sanitize release fuzz; do
    (cd "$T" && cmake --preset $preset > "$C/configure-$preset.log" 2>&1)
    status=$?
    [ $status = 0 ] || { say "FAILED: $preset configure exit $status ($C/configure-$preset.log)"; end 1; }
    bash "$R/tools/verification/gated.sh" "$C/gate.log" "$COMMIT $preset build (long fuzzes)" long-build 1 \
        cmake --build "$T/build/$preset" -j 4 > "$C/build-$preset.log" 2>&1
    status=$?
    [ $status = 0 ] || { say "FAILED: $preset build exit $status ($C/build-$preset.log)"; end 1; }
    say "$preset built"
done
mkdir -p "$C/long"
(cd "$T" && python3 -I tools/verification/long_fuzzes.py "$C" "$@") > "$C/long_fuzzes.out" 2>&1
status=$?
[ $status = 0 ] || { say "FAILED: long_fuzzes.py exit $status ($C/long_fuzzes.out)"; end 1; }
say "long_fuzzes.py exit 0"
end 0
