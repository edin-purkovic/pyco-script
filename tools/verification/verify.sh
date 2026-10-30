#!/bin/bash
# tools/verification/verify.sh: a snapshot's verification, once, after every fix (CLAUDE.md): first the preflight (the
# rows' edits), then the gate, debug from empty and its ctest in full (AQ57); only if both pass, the reversion table
# alone (reversions.py, given the table's options, a selection by the carrying rules among them); then, only if the
# table ended with no row unapplied, unbuilt or unrun and every base passing, the presets alone (presets.sh: every suite
# on each, debug-switch the suites linking vm::run, and coverage). Otherwise it stops there, says why, and ends. The
# long fuzzes are not run here: they run on the committed bytes, after the commit, by long_fuzzes.py (CLAUDE.md, the
# user's amendment of 2026-10-29).
# Usage: bash tools/verification/verify.sh <scratch directory> <title> [table option...]
#   e.g. bash tools/verification/verify.sh /tmp/s/verify "004-00's verification" rows:WD2,NA1 trial
# The scratch directory holds verify.log, the gate's log (gate.log), the table's trees, builds and log (table/), the
# presets' logs (presets/), and the watchdog's list of logs in flight (runs_in_flight.txt).
mkdir -p "$1" || exit 1
V=$(cd "$1" && pwd)
TITLE="$2"
shift 2
TOOLS=$(cd "$(dirname "$0")" && pwd)
TREE=$(cd "$TOOLS/../.." && pwd)
L=$V/verify.log
T=$V/table/reversions.log
P=$V/presets/presets.log
FLIGHT=$V/runs_in_flight.txt
say() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> $L; }
# Our crash reports alone, by our binaries' exact names: other projects' pyco-* binaries write reports there too
# (003-10-3-3b: another project's pyco-json-tests).
ours() {
    ls ~/Library/Logs/DiagnosticReports 2>/dev/null | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-'
}
mkdir -p $V/table $V/presets
say "RUN BEGINS: $TITLE: the preflight, the gate, then the table alone, then the presets alone; this log; table options: $*; crash reports (ours) before: $(ours)"
# The preflight first, in a second (004-01b: the gate ran four minutes before a preflight that failed): the column check
# and every row's edit applying once, by the harness's own rows file.
mkdir -p $V/preflight
python3 -I $TOOLS/reversions.py $TREE $V/preflight preflight > /dev/null 2>&1
preflight=$?
if [ $preflight -ne 0 ] || ! grep -qE '^[0-9-]+ [0-9:]+ the preflight: .*PREFLIGHT PASSED$' $V/preflight/reversions.log; then
    say "the preflight failed (exit $preflight): $(grep -E 'preflight: ' $V/preflight/reversions.log | sed 's/^[0-9-]* [0-9:]* //' | tr '\n' ';'), so nothing runs"
    say "crash reports (ours) after: $(ours)"
    say "RUN ENDED"
    : > $FLIGHT
    exit 1
fi
say "$(grep -E '^[0-9-]+ [0-9:]+ the preflight: ' $V/preflight/reversions.log | sed 's/^[0-9-]* [0-9:]* //')"
# The gate (AQ57): debug from empty and its ctest in full, before the table, so a suite the snapshot broke stops the
# run in minutes, where the table would spend half an hour on bases that all fail.
G=$V/gate.log
echo $G > $FLIGHT
say "the gate: debug from empty, then ctest --preset debug (its log gate.log)"
rm -rf "$TREE/build/debug"
(cd "$TREE" && cmake --preset debug && cmake --build --preset debug && ctest --preset debug) > $G 2>&1
gate=$?
if [ $gate -ne 0 ] || ! grep -qE '^100% tests passed, 0 tests failed out of [0-9]+ ?$' $G; then
    say "the gate failed (exit $gate): $(grep -E 'tests passed|tests failed|\*\*\*Failed|Error' $G | tail -4 | tr '\n' ';'), so the table does not start"
    say "crash reports (ours) after: $(ours)"
    say "RUN ENDED"
    : > $FLIGHT
    exit 1
fi
say "the gate passed: $(grep -E '^100% tests passed' $G)"
echo $T > $FLIGHT
python3 -I $TOOLS/reversions.py $TREE $V/table "$@" > $V/table/main.out 2>&1
# Every gate reads the harness's or the presets driver's own lines, by their whole form after the timestamp: a row's
# catch can hold any words (003-10-3-3: DC3's "a loop body's entry does not start with its step" read as the table not
# starting, as at 10-3-2's first run, whose fix an earlier copy of this driver lacked).
edits=$(grep -cE ': EDIT DID NOT APPLY \([0-9]+ matches( in [^)]*)?\), so the row is not shown' $T)
builds=$(grep -cE ': BUILD FAILED, so the row is not shown: ' $T)
unrun=$(grep -cE '^[0-9-]+ [0-9:]+ ROW [A-Za-z0-9]+: NOT RUN ' $T)
# The harness's own summary lines alone, by their whole form after the timestamp: a row's name can hold the same words
# (AQ62: DV3's "not carried to its block's successors").
said=$(grep -E "^[0-9-]+ [0-9:]+ (pass 1 ended: |carried: |carried, not run here: |the fuzz column (ended: |carries)|the generator's column (ended: |carries))" $T | sed 's/^[0-9-]* [0-9:]* //' | tr '\n' ';')
say "the table: $said EDIT $edits BUILD $builds NOT RUN $unrun; $(tail -1 $T)"
if grep -qE '^[0-9-]+ [0-9:]+ (the preflight failed, so the table does not start|the rows do not load|preflight: .*PREFLIGHT FAILED|(\[[a-z]+ [0-9]+\] )?THE (GENERATOR.S |FUZZ.S )?BASE DOES NOT PASS|(fuzz |generator )?worker [0-9]+.s base failed)' $T || ! tail -1 $T | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$' || [ "$edits" != "0" ] || [ "$builds" != "0" ] || [ "$unrun" != "0" ]; then
    say "the table did not run clean, so the presets do not run"
    say "crash reports (ours) after: $(ours)"
    say "RUN ENDED"
    : > $FLIGHT
    exit 1
fi
echo $P > $FLIGHT
bash $TOOLS/presets.sh $V/presets "$TITLE: every suite and ctest entry" > $P 2>&1
# The presets driver stamps its lines through a process of its own, which may still be writing when the driver exits
# (003-10-3-3b: the coverage lines were read before they were there): wait for its last line.
for second in $(seq 1 60); do
    tail -1 $P | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$' && break
    sleep 1
done
passed=$(grep -cE '^[0-9-]+ [0-9:]+   ctest: 100% tests passed, 0 tests failed out of [0-9]+ ?$' $P)
say "the presets: $passed of 6 presets' ctest passed; $(grep -E '  coverage: (100%|pyco_script coverage: the library|pyco-script-coverage-codes)|crash reports after' $P | sed 's/^[0-9-]* [0-9:]* //' | tr '\n' ';')"
if [ "$passed" != "6" ] || ! grep -qE '^[0-9-]+ [0-9:]+   coverage: 100% tests passed, 0 tests failed out of 1$' $P || ! tail -1 $P | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$'; then
    say "the presets did not all pass"
    say "crash reports (ours) after: $(ours)"
    say "RUN ENDED"
    : > $FLIGHT
    exit 1
fi
say "crash reports (ours) after: $(ours)"
say "RUN ENDED"
: > $FLIGHT
