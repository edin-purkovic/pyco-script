#!/bin/bash
# tools/verification/verify.sh: a snapshot's verification, once, after every fix (CLAUDE.md): first the preflight (the
# rows' edits); then the checks, the debug and sanitize presets (presets.sh: debug from empty, every suite, the stacks
# and ctest in full; then sanitize's), every snapshot's (CLAUDE.md, the amendment of 2026-11-04, evening). Given table
# options, a stage's last half: the reversion table (reversions.py) starts with the checks, its second worker held
# (`held:1`, added unless the options give one), and stopped when the checks fail. The slot the checks free goes to the
# other presets (dev, release, debug-switch the suites linking vm::run, fuzz and coverage), which share the machine
# with the table (CLAUDE.md, the second amendment of 2026-11-03: a growth failure or a limit hit while sharing reruns
# alone before it counts; the table's catches are judged by their marks). When they end, their slot goes to the
# table's held worker (`join_1`), only if pass 1's rows left would take worker 0 longer than a base build, or for the
# columns once pass 1 has ended (AQ148: a join at the checks' end ran three of our heavy runs beside the presets, and
# its worker's base build ended as pass 1 did). Every heavy run takes its slot through pyco-script's gate (gate.py,
# AQ159): the presets each preset, the table each worker, so the count beside every run of ours, development work's
# included, is the gate's; every start logs it and our processes' footprint. A stage's last half runs the fuzz preset's
# seeded entries first (FIRST_ENTRY), beside the checks and before the table, since a fault it finds is the library's and
# changes what every other run judges (006/05-3: AQ674, found by the last of three presets, after debug, sanitize and
# two hours of the table had run on bytes its fix replaced). Its failure stops the checks, and no table starts; its
# timeout, a load mark, is said and leaves the entry to the fuzz preset's own ctest. It ends with the results; a table
# with a row unapplied, unbuilt or unrun, or a base failing, or a preset failing, is said. The long fuzzes are not run here: they run on the committed
# bytes, after the commit, by long_fuzzes.py.
# Usage: bash tools/verification/verify.sh <scratch directory> <title> [table option...]
#   e.g. bash tools/verification/verify.sh /tmp/s/verify "005-04-2's verification" rows:A1,A2 workers:2
#   With no table option, the checks alone: an ordinary snapshot's verification.
#   `checks+rows:<keys>` (AQ173): the preflight, the checks and those rows alone (the table's `rows:<keys>`), and then
#   it stops, starting no other preset: a half's own checks with its new rows run alone, as `rows:` alone keeps a stage's
#   last half's meaning (the table and every preset).
# The scratch directory holds verify.log, the table's trees, builds and log (table/), the presets' logs
# (presets/checks/, and the other presets' two halves, presets/rest/ and presets/rest-b/, with presets/alone.log),
# the entry run first (presets/first/), and the watchdog's list of logs in flight (runs_in_flight.txt).
# AQ339: the other presets run in two halves at once (fuzz, the longest, in one; the rest in the other), each half's
# presets holding the `presets` group at limit 2, so beside the table one runs and once it ends two do, within
# pyco-script's two slots. A suite either half failed while sharing by a load mark or a growth ratio alone
# (presets.sh's rerun_alone.txt) runs again alone once both halves end, and counts by that run.
# Every preset records its suites' entries and verdicts (presets_carry.py), merged at the end into presets/store.json,
# which a later verification gives as PRESETS_CARRY=<store> to carry each suite whose code is the same (11 R13).
# pyco-script's heavy runs in use, by its one gate (gate.py, AQ159), which every driver, the table's workers and
# development work take their slots through: its count and what makes it.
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
# AQ148 (b): whether a second pass-1 worker is worth its slot, from the table's log: `yes` when the rows pass 1 has
# left would take worker 0, at its pace so far, longer than worker 0's base build took; `no` once pass 1 has ended
# or before any row has run; `columns` when pass 1 ended and the table runs on (a column's second worker may join).
second_worker() {
    python3 -I - "$1" <<'PYTHON'
import datetime, re, sys
lines = [line.rstrip("\n") for line in open(sys.argv[1], encoding="utf-8", errors="replace")]
def when(line):
    return datetime.datetime.strptime(line[:19], "%Y-%m-%d %H:%M:%S")
if any(re.match(r"^\S+ \S+ RUN ENDED$", line) for line in lines):
    print("no"); sys.exit()
if any(re.match(r"^\S+ \S+ pass 1 ended: ", line) for line in lines):
    print("columns"); sys.exit()
begun = [line for line in lines if re.match(r"^\S+ \S+ pass 1 begins: \d+ rows$", line)]
base = [line for line in lines if re.match(r"^\S+ \S+ \[worker 0\] pass 1 base build: ", line)]
rows = [line for line in lines if re.match(r"^\S+ \S+ \[worker \d+\] ROW \S+ .*\(pass 1\)", line)]
if not begun or not base or not rows:
    print("no"); sys.exit()
total = int(re.search(r"pass 1 begins: (\d+) rows", begun[0]).group(1))
build = (when(base[0]) - when(begun[0])).total_seconds()
pace = (when(rows[-1]) - when(base[0])).total_seconds() / len(rows)
print("yes" if (total - len(rows)) * pace > build else "no")
PYTHON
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
# The entries a stage's verification runs first, by ctest's names: one a target.
FIRST_ENTRY='^pyco-script-fuzzer-runs-are-the-seeds-'
# What the first entries' run says, from its presets log and its ctest log: `passed` (the entries, or their carried runs,
# and the run's end), `load` (ctest's timeout and no other failure) or `failed` (anything else, a build's failure and a
# run without its end included).
first_said() {
    local log=$1 ctest_log=$2
    if ! tail -1 "$log" 2>/dev/null | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$' || grep -qE ': (configure|build) failed' "$log"; then
        echo failed
    elif grep -qE '^[0-9-]+ [0-9:]+   ctest: 100% tests passed, 0 tests failed out of [0-4] ?$' "$log"; then
        echo passed
    elif grep -qE '^ *[0-9]+/[0-9]+ Test +#[0-9]+: .*\*\*\*Timeout' "$ctest_log" 2>/dev/null && ! grep -E '^ *[0-9]+/[0-9]+ Test +#[0-9]+: .*\*\*\*' "$ctest_log" | grep -qv '\*\*\*Timeout'; then
        echo load
    else
        echo failed
    fi
}
# The presets run after the checks, beside the table: none in `checks+rows:` (AQ173), every other preset otherwise.
rest_presets() {
    case "$1" in
        checks+rows:*) echo "";;
        *) echo "dev release debug-switch fuzz coverage";;
    esac
}
# `verify.sh self-test`: checks_passed on checks' logs made for it, and second_worker on tables' logs made for it (the
# gate's count is gate.py's self-test); prints `verify self-test: passed` or what failed.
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
    # AQ148 (b): 100 rows, a base build of 8 minutes, 10 rows in 2 minutes: 90 left at 12 s are 18 minutes, worth a
    # worker; with 90 done in the same pace's time, 10 left are 2 minutes, not worth one; pass 1 ended is the columns'.
    { echo '2026-11-10 12:00:00 pass 1 begins: 100 rows'; echo '2026-11-10 12:08:00 [worker 0] pass 1 base build: passed'
      for i in $(seq 1 10); do echo "2026-11-10 12:$(printf %02d $((8 + i / 5))):$(printf %02d $(( (i * 12) % 60 ))) [worker 0] ROW R$i a row (pass 1): FAIL x"; done; } > $D/pace
    [ "$(second_worker $D/pace)" = yes ] || { echo "verify self-test: FAILED: 90 rows left at 12 s each must be worth a worker beside an 8-minute build"; failed=1; }
    { echo '2026-11-10 12:00:00 pass 1 begins: 100 rows'; echo '2026-11-10 12:08:00 [worker 0] pass 1 base build: passed'
      for i in $(seq 1 90); do echo "2026-11-10 $(printf %02d $((12 + (480 + i * 12) / 3600))):$(printf %02d $(( ((480 + i * 12) % 3600) / 60 ))):$(printf %02d $(( (i * 12) % 60 ))) [worker 0] ROW R$i a row (pass 1): FAIL x"; done; } > $D/pace
    [ "$(second_worker $D/pace)" = no ] || { echo "verify self-test: FAILED: 10 rows left at 12 s each must not be worth a worker beside an 8-minute build"; failed=1; }
    echo '2026-11-10 12:30:00 pass 1 ended: 100 rows, 99 caught' >> $D/pace
    [ "$(second_worker $D/pace)" = columns ] || { echo "verify self-test: FAILED: pass 1 ended must give the columns"; failed=1; }
    # AQ173: `checks+rows:` starts no other preset; `rows:` starts every other one.
    [ -z "$(rest_presets checks+rows:A1,A2)" ] || { echo "verify self-test: FAILED: checks+rows: must start no other preset"; failed=1; }
    [ "$(rest_presets rows:A1,A2)" = "dev release debug-switch fuzz coverage" ] || { echo "verify self-test: FAILED: rows: must start every other preset"; failed=1; }
    # The entry run first: passed, passed by a carried run, timed out, failed, not built, and a run with no end.
    ended='2026-11-05 04:31:00 RUN ENDED'
    printf '2026-11-05 04:30:00   ctest: 100%% tests passed, 0 tests failed out of 4 \n%s\n' "$ended" > $D/first
    : > $D/first-ctest
    [ "$(first_said $D/first $D/first-ctest)" = passed ] || { echo "verify self-test: FAILED: the first entry's pass must be passed"; failed=1; }
    printf '2026-11-05 04:30:00   ctest: 100%% tests passed, 0 tests failed out of 0 \n%s\n' "$ended" > $D/first
    [ "$(first_said $D/first $D/first-ctest)" = passed ] || { echo "verify self-test: FAILED: the first entry carried must be passed"; failed=1; }
    printf '2026-11-05 04:30:00   ctest: 0%% tests passed, 1 tests failed out of 1 \n%s\n' "$ended" > $D/first
    echo '4/4 Test #31: pyco-script-fuzzer-runs-are-the-seeds-sources ....***Timeout 3150.05 sec' > $D/first-ctest
    [ "$(first_said $D/first $D/first-ctest)" = load ] || { echo "verify self-test: FAILED: the first entry's timeout must be a load mark"; failed=1; }
    echo '3/4 Test #30: pyco-script-fuzzer-runs-are-the-seeds-blocks ....***Failed   32.01 sec' > $D/first-ctest
    [ "$(first_said $D/first $D/first-ctest)" = failed ] || { echo "verify self-test: FAILED: the first entry's failure must be failed"; failed=1; }
    printf '2026-11-05 04:30:00 fuzz: build failed: x.cpp:1: error: y\n%s\n' "$ended" > $D/first
    [ "$(first_said $D/first $D/no_such_log)" = failed ] || { echo "verify self-test: FAILED: a first entry not built must be failed"; failed=1; }
    printf '2026-11-05 04:30:00   ctest: 100%% tests passed, 0 tests failed out of 1 \n' > $D/first
    [ "$(first_said $D/first $D/first-ctest)" = failed ] || { echo "verify self-test: FAILED: a first entry whose run did not end must be failed"; failed=1; }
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
T=$V/table/reversions.log
P1=$V/presets/checks/presets.log
P2=$V/presets/rest/presets.log
P2B=$V/presets/rest-b/presets.log
PF=$V/presets/first/presets.log
ALONE=$V/presets/alone.log
FLIGHT=$V/runs_in_flight.txt
say() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> $L; }
# Our crash reports alone, by our binaries' exact names: other projects' pyco-* binaries write reports there too
# (003-10-3-3b: another project's pyco-json-tests).
ours() {
    ls ~/Library/Logs/DiagnosticReports 2>/dev/null | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-'
}
mkdir -p $V/table $V/presets/checks $V/presets/first $V/presets/rest $V/presets/rest-b
source "$TOOLS/lldb_verdict.sh"
with_table=$([ $# -gt 0 ] && echo yes || echo no)
# AQ173: `checks+rows:<keys>` is the table's `rows:<keys>` with no other preset after the checks.
mode="${1:-}"
REST=$(rest_presets "$mode")
if [ "${mode#checks+rows:}" != "$mode" ]; then
    set -- "rows:${mode#checks+rows:}" "${@:2}"
fi
say "RUN BEGINS: $TITLE: the preflight, then the checks (debug and sanitize)$([ $with_table = yes ] && echo ' with the table, then the other presets'); this log; table options: ${*:-none}; crash reports (ours) before: $(ours)"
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
# The checks, in a process group of their own, beside the entry a stage runs first (when the fuzz preset is one of its
# presets), the fuzz build with it, both in the `presets` group at limit 2.
first=none
built=""
[ $with_table = yes ] && [[ " $REST " == *" fuzz "* ]] && first=due
say "the checks: the debug preset from empty, then sanitize, every suite and ctest (presets/checks/presets.log), through the gate; in use before them: $(in_use); our footprint $(ours_footprint)"
PRESETS="debug sanitize" PRESETS_LIMIT=2 PRESETS_STORE=$V/presets/checks/store.json perl -e 'setpgrp(0,0); exec @ARGV' bash $TOOLS/presets.sh $V/presets/checks "$TITLE: the checks" > $V/presets/checks/stdout.log 2>&1 &
checks=$!
if [ $first = due ]; then
    printf '%s\n%s\n' $P1 $PF > $FLIGHT
    while [ "$(at_the_gate $P1)" = no ] && kill -0 $checks 2>/dev/null; do
        sleep 2
    done
    say "the seeded entry first, beside the checks, no table before it ends: the fuzz preset from empty and $FIRST_ENTRY (presets/first/presets.log)"
    SUITES=" " CTEST_REGEX="$FIRST_ENTRY" PRESETS=fuzz PRESETS_LIMIT=2 PRESETS_STORE=$V/presets/first/store.json bash $TOOLS/presets.sh $V/presets/first "$TITLE: the entry run first" > $V/presets/first/stdout.log 2>&1
    for second in $(seq 1 60); do
        tail -1 $PF 2>/dev/null | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$' && break
        sleep 1
    done
    first=$(first_said $PF $V/presets/first/fuzz-ctest.log)
    say "the seeded entry: $first: $(grep -E '  ctest: |failed: ' $PF | sed 's/^[0-9-]* [0-9:]* *//' | tr '\n' ';')"
    if [ $first = failed ]; then
        # The checks' group ends with its shell; a suite debugserver started is in another, ended by this tree's path.
        kill -TERM -- -$checks 2>/dev/null
        wait $checks
        pkill -9 -f "^$TREE/build/(debug|sanitize)/bin/pyco-script-" 2>/dev/null
        say "so the checks are stopped and no table starts: the library's fault is fixed first"
        say "crash reports (ours) after: $(ours)"
        say "THE VERIFICATION DID NOT PASS"
        say "RUN ENDED"
        : > $FLIGHT
        exit 1
    fi
    built=fuzz
fi
# The table, in a process group of its own, beside the checks, its second worker held until they end.
if [ $with_table = yes ]; then
    options=("$@")
    printf '%s\n' "$@" | grep -q '^held:' || options+=("held:1")
    printf '%s\n%s\n' $P1 $T > $FLIGHT
    perl -e 'setpgrp(0,0); exec @ARGV' python3 -I $TOOLS/reversions.py $TREE $V/table "${options[@]}" > $V/table/main.out 2>&1 &
    table=$!
    say "the table begins beside the checks (pid $table, its own group), its second worker held: ${options[*]}; our footprint $(ours_footprint)"
else
    echo $P1 > $FLIGHT
fi
wait $checks
# The presets driver stamps its lines through a process of its own, which may still be writing when it exits
# (003-10-3-3b): wait for its last line.
for second in $(seq 1 60); do
    tail -1 $P1 | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$' && break
    sleep 1
done
if [ "$(checks_passed $P1)" != yes ]; then
    say "the checks failed: $(grep -E 'build failed|configure failed|  ctest: ' $P1 | sed 's/^[0-9-]* [0-9:]* //' | tr '\n' ';')$([ $with_table = yes ] && echo ', so the table is stopped')"
    if [ $with_table = yes ]; then
        kill -TERM $table 2>/dev/null
        wait $table
    fi
    say "crash reports (ours) after: $(ours)"
    say "THE VERIFICATION DID NOT PASS"
    say "RUN ENDED"
    : > $FLIGHT
    exit 1
fi
say "the checks passed: $(grep -E '  ctest: ' $P1 | sed 's/^[0-9-]* [0-9:]* *//' | tr '\n' ';') cases nearing their limit: $(grep -c 'NEARING ITS LIMIT' $P1) (AQ220)"
if [ $with_table = no ]; then
    say "crash reports (ours) after: $(ours)"
    say "RUN ENDED"
    : > $FLIGHT
    exit 0
fi
# AQ148 (b): the checks' slot goes to the other presets first; the table's held worker joins only after them (below).
printf '%s\n%s\n%s\n' $T $P2 $P2B > $FLIGHT
# The other presets take their slots through the gate, preset by preset, beside the table's workers and any other heavy
# run of ours (AQ88: they had waited on the long fuzzes' end at 02-1, when the table's end had freed a slot two hours
# before; AQ159: one count for every run of ours).
(
    if [ -z "$REST" ]; then
        say "no other preset: checks+rows: (AQ173)"
        exit 0
    fi
    REST_A=$(echo $REST | tr ' ' '\n' | grep -vx fuzz | tr '\n' ' ')
    REST_B=$(echo $REST | tr ' ' '\n' | grep -x fuzz | tr '\n' ' ')
    say "the other presets begin in two halves at once (AQ339), ${REST_B:-nothing}first, at the gate before ${REST_A}start, through the gate; in use before them: $(in_use); our footprint $(ours_footprint)"
    half_b=""
    if [ -n "$REST_B" ]; then
        done_first=""
        [ $first = passed ] && done_first=$FIRST_ENTRY
        PRESETS="$REST_B" PRESETS_BUILT=$built CTEST_DONE=$done_first PRESETS_LIMIT=2 PRESETS_SHARED=1 PRESETS_STORE=$V/presets/rest-b/store.json bash $TOOLS/presets.sh $V/presets/rest-b "$TITLE: the other presets (${REST_B% }), beside the table" > $V/presets/rest-b/stdout.log 2>&1 &
        half_b=$!
        # The half that sets the end first in the gate's line (2026-11-24): the other starts once it is there.
        while [ "$(at_the_gate $P2B)" = no ] && kill -0 $half_b 2>/dev/null; do
            sleep 2
        done
        say "the fuzz half is at the gate: $(grep -E ' gate: the [a-z-]+ preset (waits|claims)' $P2B | head -1 | sed 's/^[0-9-]* [0-9:]* //' | cut -c1-120)"
    fi
    PRESETS="$REST_A" PRESETS_LIMIT=2 PRESETS_SHARED=1 PRESETS_STORE=$V/presets/rest/store.json bash $TOOLS/presets.sh $V/presets/rest "$TITLE: the other presets (${REST_A% }), beside the table" > $V/presets/rest/stdout.log 2>&1 &
    half_a=$!
    wait $half_a
    [ -n "$half_b" ] && wait $half_b
    # Their slot to the table's held worker, when the table still has work a second worker can shorten (AQ148 (b)).
    case "$(second_worker $T)" in
        yes) touch $V/table/join_1; say "join_1 made after the presets: pass 1's rows left outlast a base build; in use: $(in_use); our footprint $(ours_footprint)";;
        columns) touch $V/table/join_1; say "join_1 made after the presets, for the table's columns; in use: $(in_use); our footprint $(ours_footprint)";;
        *) say "no second worker after the presets: the table's rows left don't outlast a base build, or it has ended";;
    esac
) &
presets=$!
wait $table
# Every gate reads the harness's or the presets driver's own lines, by their whole form after the timestamp: a row's
# catch can hold any words (003-10-3-3: DC3's "a loop body's entry does not start with its step" read as the table not
# starting, as at 10-3-2's first run, whose fix an earlier copy of this driver lacked).
edits=$(grep -cE ': EDIT DID NOT APPLY \([0-9]+ matches( in [^)]*)?\), so the row is not shown' $T)
builds=$(grep -cE ': BUILD FAILED, so the row is not shown: ' $T)
relinks=$(grep -cE ': BUILD DID NOT RELINK [^,]*(, [^,]*)*, so the row is not shown \(AQ323\)' $T)
unrun=$(grep -cE '^[0-9-]+ [0-9:]+ ROW [A-Za-z0-9]+: NOT RUN ' $T)
# The harness's own summary lines alone, by their whole form after the timestamp: a row's name can hold the same words
# (AQ62: DV3's "not carried to its block's successors").
said=$(grep -E "^[0-9-]+ [0-9:]+ (pass 1 ended: |not in the passes: |carried, not run here: |the fuzz column (ended: |carries)|the generator's column (ended: |carries))" $T | sed 's/^[0-9-]* [0-9:]* //' | tr '\n' ';')
say "the table: $said EDIT $edits BUILD $builds RELINK $relinks NOT RUN $unrun; $(tail -1 $T)"
say "$(grep -E '^[0-9-]+ [0-9:]+ catches by load marks alone, to rerun alone \(AQ78\): ' $T | sed 's/^[0-9-]* [0-9:]* //')"
clean=yes
if grep -qE '^[0-9-]+ [0-9:]+ (the preflight failed, so the table does not start|the rows do not load|preflight: .*PREFLIGHT FAILED|(\[[a-z]+ [0-9]+\] )?THE (GENERATOR.S |FUZZ.S )?BASE DOES NOT PASS|(fuzz |generator )?worker [0-9]+.s base failed)' $T || ! tail -1 $T | grep -qE '^[0-9-]+ [0-9:]+ RUN ENDED$' || [ "$edits" != "0" ] || [ "$builds" != "0" ] || [ "$relinks" != "0" ] || [ "$unrun" != "0" ]; then
    say "the table did not run clean"
    clean=no
fi
wait $presets
if [ -z "$REST" ]; then
    say "crash reports (ours) after: $(ours)"
    [ "$clean" = yes ] || say "THE VERIFICATION DID NOT PASS"
    say "RUN ENDED"
    : > $FLIGHT
    [ "$clean" = yes ]
    exit $?
fi
halves=$P2
[ -s $P2B ] && halves="$P2 $P2B"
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
python3 -I - $V/presets/store.json $V/presets/checks/store.json $V/presets/first/store.json $V/presets/rest/store.json $V/presets/rest-b/store.json <<'PYTHON'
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
