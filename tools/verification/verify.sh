#!/bin/bash
# tools/verification/verify.sh: a snapshot's verification, once, after every fix (CLAUDE.md): first the preflight (the
# rows' edits); then the gate, the debug preset's own run (presets.sh's first part: debug from empty, every suite, the
# stacks and ctest in full; design §10, where the gate's ctest and the presets' debug ctest had run twice on the same
# bytes); only if both pass, the reversion table (reversions.py, given the table's options) and the other presets
# (presets.sh's second part: dev, release, sanitize, debug-switch the suites linking vm::run, fuzz and coverage) at
# once, sharing the machine (CLAUDE.md, the second amendment of 2026-11-03: a growth failure or a limit hit while
# sharing reruns alone before it counts; the table's catches are judged by their marks). It ends with the table's and
# the presets' results; a table with a row unapplied, unbuilt or unrun, or a base failing, or a preset failing, is said.
# The long fuzzes are not run here: they run on the committed bytes, after the commit, by long_fuzzes.py (CLAUDE.md,
# the user's amendment of 2026-10-29).
# Usage: bash tools/verification/verify.sh <scratch directory> <title> [table option...]
#   e.g. bash tools/verification/verify.sh /tmp/s/verify "004-00's verification" rows:WD2,NA1 trial
# The scratch directory holds verify.log, the table's trees, builds and log (table/), the presets' logs (presets/debug/
# and presets/rest/), and the watchdog's list of logs in flight (runs_in_flight.txt).
# pyco-script's heavy runs in use (AQ88): the table's running workers while its log has not ended (AQ96), and each of
# the logs named (our other heavy runs) not yet at RUN ENDED. Arguments: the table's log, its workers, then the other
# logs.
slots_in_use() {
    local table=$1 workers=$2 used=0 log count
    shift 2
    # The table's own count while it runs, `slots.txt` beside its log (AQ96: its workers as running, a held one once it
    # joins, one in pass 2); its workers as given until it writes one.
    if ! tail -1 "$table" 2>/dev/null | grep -qE 'RUN ENDED$'; then
        count=$(cat "$(dirname "$table")/slots.txt" 2>/dev/null)
        [[ "$count" =~ ^[0-9]+$ ]] || count=$workers
        used=$((used + count))
    fi
    for log in "$@"; do
        tail -1 "$log" 2>/dev/null | grep -qE 'RUN ENDED$' || used=$((used + 1))
    done
    echo $used
}
# `verify.sh self-test`: slots_in_use on logs and counts made for it; prints `verify self-test: passed` or what failed.
if [ "${1:-}" = self-test ]; then
    D=$(mktemp -d)
    printf 'x\n' > $D/running; printf 'x\nRUN ENDED\n' > $D/ended
    failed=0
    check() { [ "$(slots_in_use "$@" | tail -1)" = "${EXPECTED}" ] || { echo "verify self-test: FAILED: slots_in_use $* gave $(slots_in_use "$@"), not ${EXPECTED}"; failed=1; }; }
    EXPECTED=2 check $D/running 1 $D/running
    EXPECTED=1 check $D/ended 1 $D/running
    EXPECTED=1 check $D/running 1 $D/ended
    EXPECTED=0 check $D/ended 1 $D/ended
    EXPECTED=3 check $D/running 3
    EXPECTED=1 check $D/missing 1
    # AQ96: workers:3 held:1 with no join file, as the table writes it, is 1; the count is the table's, not the option's.
    mkdir $D/table; printf 'x\n' > $D/table/reversions.log; printf '1\n' > $D/table/slots.txt
    EXPECTED=1 check $D/table/reversions.log 3
    EXPECTED=2 check $D/table/reversions.log 3 $D/running
    printf 'x\nRUN ENDED\n' > $D/table/reversions.log
    EXPECTED=0 check $D/table/reversions.log 3
    rm -rf $D
    [ $failed = 0 ] && echo "verify self-test: passed"
    exit $failed
fi
mkdir -p "$1" || exit 1
V=$(cd "$1" && pwd)
TITLE="$2"
shift 2
TOOLS=$(cd "$(dirname "$0")" && pwd)
TREE=$(cd "$TOOLS/../.." && pwd)
L=$V/verify.log
T=$V/table/reversions.log
P1=$V/presets/debug/presets.log
P2=$V/presets/rest/presets.log
FLIGHT=$V/runs_in_flight.txt
say() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> $L; }
# Our crash reports alone, by our binaries' exact names: other projects' pyco-* binaries write reports there too
# (003-10-3-3b: another project's pyco-json-tests).
ours() {
    ls ~/Library/Logs/DiagnosticReports 2>/dev/null | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-'
}
mkdir -p $V/table $V/presets/debug $V/presets/rest
say "RUN BEGINS: $TITLE: the preflight, the gate (the debug preset), then the table and the other presets at once; this log; table options: $*; crash reports (ours) before: $(ours)"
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
# The gate (AQ57, design §10): the debug preset's own run, from empty, before the table, so a suite the snapshot broke
# stops the run in minutes.
echo $P1 > $FLIGHT
say "the gate: the debug preset, from empty, every suite and ctest (its log presets/debug/presets.log)"
PRESETS=debug bash $TOOLS/presets.sh $V/presets/debug "$TITLE: the debug preset, the gate" > $V/presets/debug/stdout.log 2>&1
# The presets driver stamps its lines through a process of its own, which may still be writing when it exits
# (003-10-3-3b): wait for its last line.
for second in $(seq 1 60); do
    tail -1 $P1 | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$' && break
    sleep 1
done
if ! grep -qE '^[0-9-]+ [0-9:]+   ctest: 100% tests passed, 0 tests failed out of [0-9]+ ?$' $P1; then
    say "the gate failed: $(grep -E 'build failed|configure failed|  ctest: ' $P1 | sed 's/^[0-9-]* [0-9:]* //' | tr '\n' ';'), so the table does not start"
    say "crash reports (ours) after: $(ours)"
    say "RUN ENDED"
    : > $FLIGHT
    exit 1
fi
say "the gate passed: $(grep -E '  ctest: ' $P1 | sed 's/^[0-9-]* [0-9:]* *//')"
# The table and the other presets at once.
printf '%s\n%s\n' $T $P2 > $FLIGHT
python3 -I $TOOLS/reversions.py $TREE $V/table "$@" > $V/table/main.out 2>&1 &
table=$!
# The other presets start once a slot of pyco-script's is free: PRESETS_SLOTS of them (2), against the table's running
# workers while it runs and each of PRESETS_AFTER's logs (our other heavy runs, space-separated, such as the long fuzzes on the
# commit before) not yet at RUN ENDED. AQ88: they had waited on the long fuzzes' end at 02-1, when the table's end had
# freed a slot two hours before.
workers=$(printf '%s\n' "$@" | sed -n 's/^workers://p' | tail -1)
workers=${workers:-3}
(
    slots=${PRESETS_SLOTS:-2}
    if [ "$(slots_in_use $T $workers ${PRESETS_AFTER:-})" -ge "$slots" ]; then
        say "the other presets wait for a slot of pyco-script's $slots: $(slots_in_use $T $workers ${PRESETS_AFTER:-}) in use, by the table and ${PRESETS_AFTER:-no other run}"
        until [ "$(slots_in_use $T $workers ${PRESETS_AFTER:-})" -lt "$slots" ]; do
            sleep 60
        done
        say "the other presets begin: $(slots_in_use $T $workers ${PRESETS_AFTER:-}) of pyco-script's $slots slots in use"
    fi
    PRESETS="dev release sanitize debug-switch fuzz coverage" PRESETS_GATE=1 bash $TOOLS/presets.sh $V/presets/rest "$TITLE: the other presets, beside the table" > $V/presets/rest/stdout.log 2>&1
) &
presets=$!
wait $table
# Every gate reads the harness's or the presets driver's own lines, by their whole form after the timestamp: a row's
# catch can hold any words (003-10-3-3: DC3's "a loop body's entry does not start with its step" read as the table not
# starting, as at 10-3-2's first run, whose fix an earlier copy of this driver lacked).
edits=$(grep -cE ': EDIT DID NOT APPLY \([0-9]+ matches( in [^)]*)?\), so the row is not shown' $T)
builds=$(grep -cE ': BUILD FAILED, so the row is not shown: ' $T)
unrun=$(grep -cE '^[0-9-]+ [0-9:]+ ROW [A-Za-z0-9]+: NOT RUN ' $T)
# The harness's own summary lines alone, by their whole form after the timestamp: a row's name can hold the same words
# (AQ62: DV3's "not carried to its block's successors").
said=$(grep -E "^[0-9-]+ [0-9:]+ (pass 1 ended: |not in the passes: |carried, not run here: |the fuzz column (ended: |carries)|the generator's column (ended: |carries))" $T | sed 's/^[0-9-]* [0-9:]* //' | tr '\n' ';')
say "the table: $said EDIT $edits BUILD $builds NOT RUN $unrun; $(tail -1 $T)"
say "$(grep -E '^[0-9-]+ [0-9:]+ catches by load marks alone, to rerun alone \(AQ78\): ' $T | sed 's/^[0-9-]* [0-9:]* //')"
clean=yes
if grep -qE '^[0-9-]+ [0-9:]+ (the preflight failed, so the table does not start|the rows do not load|preflight: .*PREFLIGHT FAILED|(\[[a-z]+ [0-9]+\] )?THE (GENERATOR.S |FUZZ.S )?BASE DOES NOT PASS|(fuzz |generator )?worker [0-9]+.s base failed)' $T || ! tail -1 $T | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$' || [ "$edits" != "0" ] || [ "$builds" != "0" ] || [ "$unrun" != "0" ]; then
    say "the table did not run clean"
    clean=no
fi
wait $presets
for second in $(seq 1 60); do
    tail -1 $P2 | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$' && break
    sleep 1
done
passed=$(cat $P1 $P2 | grep -cE '^[0-9-]+ [0-9:]+   ctest: 100% tests passed, 0 tests failed out of [0-9]+ ?$')
say "the presets: $passed of 6 presets' ctest passed; $(grep -E '  coverage: (100%|pyco_script coverage: the library|pyco-script-coverage-codes)|crash reports after' $P2 | sed 's/^[0-9-]* [0-9:]* //' | tr '\n' ';')"
if [ "$passed" != "6" ] || ! grep -qE '^[0-9-]+ [0-9:]+   coverage: 100% tests passed, 0 tests failed out of 1$' $P2 || ! tail -1 $P2 | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$'; then
    say "the presets did not all pass"
    clean=no
fi
say "crash reports (ours) after: $(ours)"
[ "$clean" = yes ] || say "THE VERIFICATION DID NOT PASS"
say "RUN ENDED"
: > $FLIGHT
[ "$clean" = yes ]
