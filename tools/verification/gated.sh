#!/bin/bash
# tools/verification/gated.sh: one development run (a build, a suite, a probe) through pyco-script's gate (gate.py,
# AQ159): it takes a slot before it starts and gives it back at its end, however it ends, so development work and the
# drivers are counted in one place. Its start and end go to the log with the machine's state. A build should name its
# directory by its absolute path (`cmake --build <tree>/build/debug -j 4`), so an ungated one is seen by path too.
# The group is what the run waits beside (AQ298): `dev` for a development build or suite, `measure` for a long
# results-only measure, so a debug build never waits behind it in `dev`'s one slot, and `long-build` for long_start.sh's
# builds; the long fuzzes' processes are `long-fuzz`, through long_fuzzes.py.
# Usage: bash tools/verification/gated.sh <log> <what> <group> <limit> <command...>, e.g.
#   bash tools/verification/gated.sh $S/dev.log "build semantic" dev 2 cmake --build $PWD/build/debug -j 4 --target ...
set -u
LOG=$1
WHAT=$2
GROUP=$3
LIMIT=$4
shift 4
# A build of a preset's directory is refused while its cache differs from the preset (AQ417, preset_held.py).
previous=""
for argument in "$@"; do
    if [ "$previous" = "--build" ]; then
        if ! differences=$(python3 -I "$(dirname "$0")/preset_held.py" "$argument"); then
            echo "$(date '+%F %T') NOT STARTED: $WHAT: the cache differs from its preset (cmake --preset sets it again): $differences" >> "$LOG"
            exit 1
        fi
    fi
    previous=$argument
done
# The installed gate (AQ338), else this tree's.
GATE=$(python3 -I "$(dirname "$0")/installed_gate.py")
claim=$(python3 -I "$GATE" acquire "$WHAT" "$GROUP" "$LIMIT" $$ "$LOG") || { echo "$(date '+%F %T') NOT STARTED: $WHAT: the gate failed" >> "$LOG"; exit 1; }
trap 'python3 -I "$GATE" release "$claim"' EXIT
echo "$(date '+%F %T') begins: $WHAT; level $(sysctl -n kern.memorystatus_vm_pressure_level), swap $(sysctl -n vm.swapusage | awk '{print $6}')" >> "$LOG"
"$@"
status=$?
echo "$(date '+%F %T') ends: $WHAT (exit $status)" >> "$LOG"
exit $status
