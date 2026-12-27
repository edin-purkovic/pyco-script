#!/bin/bash
# tools/verification/verify.sh: a tree's verification, once, after every fix (CLAUDE.md): first the preflight, the cut's
# own rows' edits among it; then the checks, the debug and sanitize presets (presets.sh: debug from empty, every suite,
# the stacks and ctest in full; then sanitize's). Given `presets`, a milestone's, the other presets after them: dev,
# release, debug-switch the suites linking vm::run, fuzz and coverage, in two halves at once (AQ339: fuzz, the longest,
# in one, at the gate first; the rest in the other). Every preset takes its slot through pyco-script's gate (gate.py,
# AQ159), so the count beside every run of ours is the gate's; every start logs it and our processes' footprint. A suite
# either half failed while sharing by a load mark or a growth ratio alone (presets.sh's rerun_alone.txt) runs again
# alone once both halves end, and counts by that run. It ends with the results; a preset failing is said. The long
# fuzzes are not run here: they run on the committed bytes, after the commit, by long_fuzzes.py.
# Usage: bash tools/verification/verify.sh <scratch directory> <title> [presets]
# The scratch directory holds verify.log, the presets' logs (presets/checks/, and the other presets' two halves,
# presets/rest/ and presets/rest-b/, with presets/alone.log), and the watchdog's list of logs in flight
# (runs_in_flight.txt). Every preset records its suites' entries and verdicts (presets_carry.py), merged at the end into
# presets/store.json, which a later verification gives as PRESETS_CARRY=<store> to carry each suite whose code is the
# same (11 R13).

# pyco-script's heavy runs in use, by its one gate (gate.py, AQ159), which every driver, a rows' trial and development
# work take their slots through: its count and what makes it.
in_use() {
    python3 -I "$(python3 -I "$TOOLS/installed_gate.py")" used
}
# Whether the other presets' logs, its halves' (AQ339), show the four suite-running presets' ctest passed, coverage's
# entry passed, every run ended, and no suite's verdict FAILED but those run again alone and passed there (the first
# argument, presets/alone.log: a line `<preset> <suite> <verdict>` a run): `yes` or `no` (AQ299's false pass: since
# AQ258 ctest leaves out the whole runs of the suites run above, so a suite's FAILED verdict there reached no judgement,
# as release's core did at 2b).
rest_passed() {
    local alone=$1 ctests=0 failed=0 coverage=no ended=yes log count reran other
    shift
    for log in "$@"; do
        count=$(grep -cE '^[0-9-]+ [0-9:]+   ctest: 100% tests passed, 0 tests failed out of [0-9]+ ?$' "$log" 2>/dev/null)
        ctests=$((ctests + ${count:-0}))
        count=$(grep -cE '^[0-9-]+ [0-9:]+   [a-z-]+: FAILED' "$log" 2>/dev/null)
        failed=$((failed + ${count:-0}))
        grep -qE '^[0-9-]+ [0-9:]+   coverage: 100% tests passed, 0 tests failed out of 1$' "$log" 2>/dev/null && coverage=yes
        tail -1 "$log" 2>/dev/null | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$' || ended=no
    done
    reran=$(grep -cE '^[a-z-]+ [a-z-]+ passed' "$alone" 2>/dev/null)
    other=$(grep -cvE '^[a-z-]+ [a-z-]+ passed' "$alone" 2>/dev/null)
    if [ "$ctests" = 4 ] && [ "$coverage" = yes ] && [ "$ended" = yes ] && [ "$failed" = "${reran:-0}" ] && [ "${other:-0}" = 0 ]; then
        echo yes
    else
        echo no
    fi
}
# Whether the checks' log shows both presets' ctest passed and the run ended: `yes` or `no`.
# The checks passed: both presets' ctest in full, no suite's verdict under lldb FAILED (lldb_verdict.sh, AQ118: a crash
# under lldb writes no report to count), and the run ended.
checks_passed() {
    local log=$1
    if [ "$(grep -cE '^[0-9-]+ [0-9:]+   ctest: 100% tests passed, 0 tests failed out of [0-9]+ ?$' "$log" 2>/dev/null)" = 2 ] && ! grep -qE '^[0-9-]+ [0-9:]+   [a-z-]+: FAILED' "$log" 2>/dev/null &&
        tail -1 "$log" 2>/dev/null | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$'; then
        echo yes
    else
        echo no
    fi
}
# Our processes' footprint (phys_footprint, as `footprint` gives it; never resident memory, AQ101), in MB: each process
# whose command line holds the verification's scratch directory or the tree it verifies.
ours_footprint() {
    local total=0 pid kb
    for pid in $(ps -axo pid=,command= | grep -F -e "$V" -e "$TREE" | grep -v -e grep -e footprint | awk '{print $1}'); do
        kb=$(footprint -p "$pid" 2>/dev/null | sed -nE 's/.*Footprint: ([0-9.]+) (B|KB|MB|GB).*/\1 \2/p' | head -1 | awk '{v = $1; if ($2 == "B") v /= 1024; if ($2 == "MB") v *= 1024; if ($2 == "GB") v *= 1048576; printf "%d", v}')
        total=$((total + ${kb:-0}))
    done
    echo "$((total / 1024)) MB"
}
# Whether the half in `$1` has met the gate, waiting or holding its slot, or has ended: the half that sets the end (the
# fuzz preset's) is put at the gate before the other half starts, so it takes the first slot freed (006-02-2d's time
# account: the fuzz preset waited 8 min 23 s behind dev and set the verification's end).
at_the_gate() {
    if grep -qE ' gate: the [a-z-]+ preset (waits|claims)| RUN ENDED' "$1" 2>/dev/null; then echo yes; else echo no; fi
}
# `verify.sh self-test`: checks_passed, rest_passed and at_the_gate on logs made for it (the gate's count is gate.py's
# self-test); prints `verify self-test: passed` or what failed.
if [ "${1:-}" = self-test ]; then
    D=$(mktemp -d)
    failed=0
    # The checks' hand-off: both ctest lines and the end pass; one ctest line, or no end, does not.
    pass='2026-11-05 03:28:00   ctest: 100% tests passed, 0 tests failed out of 50'
    printf '%s\n%s\n2026-11-05 03:35:20 RUN ENDED\n' "$pass" "${pass/50/52}" > $D/checks
    [ "$(checks_passed $D/checks)" = yes ] || { echo "verify self-test: FAILED: checks with both ctest lines and RUN ENDED must pass"; failed=1; }
    printf '%s\n2026-11-05 03:28:00   ctest: 98%% tests passed, 1 tests failed out of 52\n2026-11-05 03:35:20 RUN ENDED\n' "$pass" > $D/checks
    [ "$(checks_passed $D/checks)" = no ] || { echo "verify self-test: FAILED: checks with a ctest failure must not pass"; failed=1; }
    printf '%s\n%s\n' "$pass" "${pass/50/52}" > $D/checks
    [ "$(checks_passed $D/checks)" = no ] || { echo "verify self-test: FAILED: checks with no RUN ENDED must not pass"; failed=1; }
    # AQ118: a suite whose run under lldb stopped, both ctest lines passing, does not pass.
    printf '2026-11-05 03:20:00   spec: FAILED (exit none, stops 1, summary 0): stop reason = EXC_BREAKPOINT\n%s\n%s\n2026-11-05 03:35:20 RUN ENDED\n' "$pass" "${pass/50/52}" > $D/checks
    [ "$(checks_passed $D/checks)" = no ] || { echo "verify self-test: FAILED: checks with a suite's FAILED verdict must not pass"; failed=1; }
    printf '2026-11-05 03:20:00   spec: passed: pyco-script-spec-tests: 40 cases\n%s\n%s\n2026-11-05 03:35:20 RUN ENDED\n' "$pass" "${pass/50/52}" > $D/checks
    [ "$(checks_passed $D/checks)" = yes ] || { echo "verify self-test: FAILED: checks with a suite's passed verdict must pass"; failed=1; }
    # AQ299: the other presets judged as the checks are: four ctest lines, coverage's and the end pass; a suite's FAILED
    # verdict among them does not, though every ctest line passes.
    coverage='2026-11-05 04:30:00   coverage: 100% tests passed, 0 tests failed out of 1'
    printf '%s\n%s\n%s\n%s\n%s\n2026-11-05 04:31:00 RUN ENDED\n' "$pass" "$pass" "$pass" "$pass" "$coverage" > $D/rest
    [ "$(rest_passed $D/none $D/rest)" = yes ] || { echo "verify self-test: FAILED: the other presets with four ctest lines, coverage's and RUN ENDED must pass"; failed=1; }
    printf '2026-11-05 04:00:00   core: FAILED (exit 1, stops 0, summary 1): FAIL a_case\n%s\n%s\n%s\n%s\n%s\n2026-11-05 04:31:00 RUN ENDED\n' "$pass" "$pass" "$pass" "$pass" "$coverage" > $D/rest
    [ "$(rest_passed $D/none $D/rest)" = no ] || { echo "verify self-test: FAILED: the other presets with a suite's FAILED verdict must not pass"; failed=1; }
    # AQ339: two halves' logs together; a FAILED suite run again alone and passed there counts as passed, and one that
    # failed alone too, or a half that did not end, does not.
    printf '%s\n%s\n%s\n%s\n2026-11-05 04:31:00 RUN ENDED\n' "$pass" "$pass" "$pass" "$coverage" > $D/half_a
    printf '2026-11-05 04:00:00   core: FAILED (exit 1, stops 0, summary 1): FAIL a_case: past its 60 s limit\n%s\n2026-11-05 04:33:00 RUN ENDED\n' "$pass" > $D/half_b
    echo 'fuzz core passed' > $D/alone
    [ "$(rest_passed $D/alone $D/half_a $D/half_b)" = yes ] || { echo "verify self-test: FAILED: two halves whose one FAILED suite passed alone must pass"; failed=1; }
    echo 'fuzz core FAILED (exit 1, stops 0, summary 1)' > $D/alone
    [ "$(rest_passed $D/alone $D/half_a $D/half_b)" = no ] || { echo "verify self-test: FAILED: a suite that failed alone too must not pass"; failed=1; }
    echo 'fuzz core passed' > $D/alone
    head -1 $D/half_b > $D/half_c
    [ "$(rest_passed $D/alone $D/half_a $D/half_c)" = no ] || { echo "verify self-test: FAILED: a half that did not end must not pass"; failed=1; }
    # The fuzz half at the gate first: a waiting or claiming line, or its end, is at the gate; its start alone is not.
    echo '2026-11-24 07:24:58 RUN BEGINS: the presets, fuzz' > $D/half
    [ "$(at_the_gate $D/half)" = no ] || { echo "verify self-test: FAILED: a half that only began must not be at the gate"; failed=1; }
    echo '2026-11-24 07:24:59 gate: the fuzz preset waits: 2 of pyco-script'"'"'s 2 heavy runs in use' >> $D/half
    [ "$(at_the_gate $D/half)" = yes ] || { echo "verify self-test: FAILED: a half waiting at the gate must be at it"; failed=1; }
    printf '2026-11-24 07:24:58 RUN BEGINS: the presets, fuzz\n2026-11-24 07:25:00 gate: the fuzz preset claims its slot beside 1 of 2\n' > $D/half
    [ "$(at_the_gate $D/half)" = yes ] || { echo "verify self-test: FAILED: a half holding its slot must be at the gate"; failed=1; }
    [ "$(at_the_gate $D/no_such_log)" = no ] || { echo "verify self-test: FAILED: no log must not be at the gate"; failed=1; }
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
P1=$V/presets/checks/presets.log
P2=$V/presets/rest/presets.log
P2B=$V/presets/rest-b/presets.log
ALONE=$V/presets/alone.log
FLIGHT=$V/runs_in_flight.txt
say() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> $L; }
# Our crash reports alone, by our binaries' exact names: other projects' pyco-* binaries write reports there too
# (003-10-3-3b: another project's pyco-json-tests).
ours() {
    ls ~/Library/Logs/DiagnosticReports 2>/dev/null | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-'
}
mkdir -p $V/presets/checks $V/presets/rest $V/presets/rest-b
source "$TOOLS/lldb_verdict.sh"
OTHERS="${1:-}"
if [ $# -gt 1 ] || { [ -n "$OTHERS" ] && [ "$OTHERS" != presets ]; }; then
    echo "verify.sh: not an option: $*; it takes \`presets\` alone" >&2
    exit 1
fi
say "RUN BEGINS: $TITLE: the preflight, then the checks (debug and sanitize)$([ -n "$OTHERS" ] && echo ', then the other presets'); this log; crash reports (ours) before: $(ours)"
# AQ360: a sanitize object holds its tree's root, so a store's sanitize suites carry only to a tree whose root has
# carry.py's fixed length (AQ76), as `carry.py root` makes one. Said at the start, where it can still be fixed.
root_length=$(python3 -I -c 'import os, sys; print(len(os.path.realpath(sys.argv[1])))' "$TREE")
fixed_length=$(python3 -I -c 'import sys; sys.path.insert(0, sys.argv[1]); import carry; print(carry.ROOT_LENGTH)' "$TOOLS")
if [ -n "${PRESETS_CARRY:-}" ] && [ "$root_length" != "$fixed_length" ]; then
    say "PRESETS_CARRY: this tree's root is $root_length characters, not carry.py's $fixed_length (AQ76), so no sanitize suite can carry: make the tree by \`carry.py root\` (AQ360)"
fi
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
say "the checks: the debug preset from empty, then sanitize, every suite and ctest (presets/checks/presets.log), through the gate; in use before them: $(in_use); our footprint $(ours_footprint)"
echo $P1 > $FLIGHT
PRESETS="debug sanitize" PRESETS_LIMIT=2 PRESETS_STORE=$V/presets/checks/store.json bash $TOOLS/presets.sh $V/presets/checks "$TITLE: the checks" > $V/presets/checks/stdout.log 2>&1
# The presets driver stamps its lines through a process of its own, which may still be writing when it exits
# (003-10-3-3b): wait for its last line.
for second in $(seq 1 60); do
    tail -1 $P1 | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$' && break
    sleep 1
done
if [ "$(checks_passed $P1)" != yes ]; then
    say "the checks failed: $(grep -E 'build failed|configure failed|  ctest: ' $P1 | sed 's/^[0-9-]* [0-9:]* //' | tr '\n' ';')"
    say "crash reports (ours) after: $(ours)"
    say "THE VERIFICATION DID NOT PASS"
    say "RUN ENDED"
    : > $FLIGHT
    exit 1
fi
say "the checks passed: $(grep -E '  ctest: ' $P1 | sed 's/^[0-9-]* [0-9:]* *//' | tr '\n' ';') cases nearing their limit: $(grep -c 'NEARING ITS LIMIT' $P1) (AQ220)"
if [ -z "$OTHERS" ]; then
    say "crash reports (ours) after: $(ours)"
    say "RUN ENDED"
    : > $FLIGHT
    exit 0
fi
# The other presets, preset by preset through the gate, beside any other heavy run of ours; the half that sets the end
# goes first in the gate's line (2026-11-24): the other starts once it is there.
clean=yes
printf '%s\n%s\n' $P2 $P2B > $FLIGHT
say "the other presets begin in two halves at once (AQ339), fuzz first, through the gate; in use before them: $(in_use); our footprint $(ours_footprint)"
PRESETS="fuzz" PRESETS_LIMIT=2 PRESETS_SHARED=1 PRESETS_STORE=$V/presets/rest-b/store.json bash $TOOLS/presets.sh $V/presets/rest-b "$TITLE: the other presets (fuzz)" > $V/presets/rest-b/stdout.log 2>&1 &
half_b=$!
while [ "$(at_the_gate $P2B)" = no ] && kill -0 $half_b 2>/dev/null; do
    sleep 2
done
say "the fuzz half is at the gate: $(grep -E ' gate: the [a-z-]+ preset (waits|claims)' $P2B | head -1 | sed 's/^[0-9-]* [0-9:]* //' | cut -c1-120)"
PRESETS="dev release debug-switch coverage" PRESETS_LIMIT=2 PRESETS_SHARED=1 PRESETS_STORE=$V/presets/rest/store.json bash $TOOLS/presets.sh $V/presets/rest "$TITLE: the other presets (dev release debug-switch coverage)" > $V/presets/rest/stdout.log 2>&1 &
half_a=$!
wait $half_a $half_b
halves="$P2 $P2B"
for log in $halves; do
    for second in $(seq 1 60); do
        tail -1 $log | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$' && break
        sleep 1
    done
done
# AQ339: each suite a half failed while sharing by a load mark or a growth ratio alone, run again alone now that
# both halves have ended, through the gate; its verdict a line of presets/alone.log.
: > $ALONE
for list in $V/presets/rest/rerun_alone.txt $V/presets/rest-b/rerun_alone.txt; do
    [ -s "$list" ] || continue
    while read -r preset suite; do
        binary=$TREE/build/$preset/bin/pyco-script-$suite-tests
        bash $TOOLS/gated.sh $V/presets/alone-gate.log "$preset's $suite suite alone (AQ339)" presets 1 perl -e 'setpgrp(0, 0); alarm shift; exec @ARGV' 1200 lldb --batch -o "process launch -X false" -k "bt 6" -k "process kill" -k quit -- "$binary" --case-times < /dev/null > $V/presets/alone-$preset-$suite.log 2>&1
        pkill -9 -f "^$binary" 2>/dev/null
        echo "$preset $suite $(lldb_verdict $V/presets/alone-$preset-$suite.log pyco-script-$suite-tests)" >> $ALONE
        say "AQ339: $preset's $suite suite, failed while sharing by a load mark or a growth ratio alone, run alone: $(tail -1 $ALONE)"
    done < "$list"
done
# The presets' stores as one, for a later run's PRESETS_CARRY (11 R13).
python3 -I - $V/presets/store.json $V/presets/checks/store.json $V/presets/rest/store.json $V/presets/rest-b/store.json <<'PYTHON'
import json, os, sys
merged = {}
for path in sys.argv[2:]:
    if os.path.exists(path):
        merged.update(json.load(open(path)))
json.dump(merged, open(sys.argv[1], "w"))
PYTHON
say "the presets' store: $V/presets/store.json, $(python3 -I -c "import json, sys; print(len(json.load(open(sys.argv[1]))))" $V/presets/store.json) suites"
passed=$(cat $P1 $halves | grep -cE '^[0-9-]+ [0-9:]+   ctest: 100% tests passed, 0 tests failed out of [0-9]+ ?$')
suites_failed=$(cat $halves | grep -cE '^[0-9-]+ [0-9:]+   [a-z-]+: FAILED')
say "the presets: $passed of 6 presets' ctest passed, $suites_failed suite verdicts FAILED in the other presets, $(grep -c . $ALONE) run again alone; $(cat $halves | grep -E '  coverage: (100%|pyco_script coverage: the library|pyco-script-coverage-codes)|crash reports after' | sed 's/^[0-9-]* [0-9:]* //' | tr '\n' ';')"
if [ "$passed" != "6" ] || [ "$(rest_passed $ALONE $halves)" != yes ]; then
    say "the presets did not all pass"
    clean=no
fi
say "crash reports (ours) after: $(ours)"
[ "$clean" = yes ] || say "THE VERIFICATION DID NOT PASS"
say "RUN ENDED"
: > $FLIGHT
[ "$clean" = yes ]
