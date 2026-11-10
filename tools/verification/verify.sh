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
# its worker's base build ended as pass 1 did). Every start logs the slots in use and our processes' footprint. Every
# worker given a slot counts as one, held or not. It ends with the results; a table with a row unapplied, unbuilt or
# unrun, or a base failing, or a preset failing, is said. The long fuzzes are not run here: they run on the committed
# bytes, after the commit, by long_fuzzes.py.
# Usage: bash tools/verification/verify.sh <scratch directory> <title> [table option...]
#   e.g. bash tools/verification/verify.sh /tmp/s/verify "005-04-2's verification" rows:A1,A2 workers:2
#   With no table option, the checks alone: an ordinary snapshot's verification.
# The scratch directory holds verify.log, the table's trees, builds and log (table/), the presets' logs
# (presets/checks/ and presets/rest/), and the watchdog's list of logs in flight (runs_in_flight.txt).
# pyco-script's heavy runs in use (AQ88): the table's running workers while its log has not ended (AQ96), and each of
# the logs named (our other heavy runs) not yet at RUN ENDED. Arguments: the table's log, its workers, then the other
# logs.
slots_in_use() {
    local table=$1 workers=$2 used=0 log count
    shift 2
    # The table's own count while it runs, `slots.txt` beside its log (AQ96: its workers as running, a held one once it
    # joins, one in pass 2); its workers as given until it writes one.
    # AQ148 (a): every worker given a slot counts, held or not: worker 0 and each `join_<k>` made, since the table
    # writes its count every 10 s and a worker joins only after a minute's readings, so a start just after a join
    # file would otherwise read a count without it.
    if ! tail -1 "$table" 2>/dev/null | grep -qE 'RUN ENDED$'; then
        count=$(cat "$(dirname "$table")/slots.txt" 2>/dev/null)
        [[ "$count" =~ ^[0-9]+$ ]] || count=$workers
        local given=1 k
        for ((k = 1; k < workers; k++)); do
            [ -e "$(dirname "$table")/join_$k" ] && given=$((given + 1))
        done
        [ $given -gt $count ] && count=$given
        used=$((used + count))
    fi
    for log in "$@"; do
        tail -1 "$log" 2>/dev/null | grep -qE 'RUN ENDED$' || used=$((used + 1))
    done
    echo $used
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
# `verify.sh self-test`: slots_in_use on logs and counts made for it, and checks_passed on checks' logs made for it;
# prints `verify self-test: passed` or what failed.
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
    # AQ148 (a): join_1 made counts worker 1 at once, whatever the table last wrote, so the presets beside it make
    # three and must not start (2c and 2d ran three of our heavy runs for eight minutes on that race).
    touch $D/table/join_1
    EXPECTED=2 check $D/table/reversions.log 3
    EXPECTED=3 check $D/table/reversions.log 3 $D/running
    [ "$(slots_in_use $D/table/reversions.log 3 $D/running)" -ge 2 ] || { echo "verify self-test: FAILED: a start beside a held worker with its join file must find no free slot"; failed=1; }
    rm $D/table/join_1
    printf 'x\nRUN ENDED\n' > $D/table/reversions.log
    EXPECTED=0 check $D/table/reversions.log 3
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
FLIGHT=$V/runs_in_flight.txt
say() { echo "$(date '+%Y-%m-%d %H:%M:%S') $*" >> $L; }
# Our crash reports alone, by our binaries' exact names: other projects' pyco-* binaries write reports there too
# (003-10-3-3b: another project's pyco-json-tests).
ours() {
    ls ~/Library/Logs/DiagnosticReports 2>/dev/null | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-'
}
mkdir -p $V/table $V/presets/checks $V/presets/rest
with_table=$([ $# -gt 0 ] && echo yes || echo no)
say "RUN BEGINS: $TITLE: the preflight, then the checks (debug and sanitize)$([ $with_table = yes ] && echo ' with the table, then the other presets'); this log; table options: ${*:-none}; crash reports (ours) before: $(ours)"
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
say "the checks: the debug preset from empty, then sanitize, every suite and ctest (presets/checks/presets.log); $([ $with_table = yes ] && echo "2 of pyco-script's slots in use with the table's worker 0" || echo "1 of pyco-script's slots in use"); our footprint $(ours_footprint)"
PRESETS="debug sanitize" bash $TOOLS/presets.sh $V/presets/checks "$TITLE: the checks" > $V/presets/checks/stdout.log 2>&1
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
say "the checks passed: $(grep -E '  ctest: ' $P1 | sed 's/^[0-9-]* [0-9:]* *//' | tr '\n' ';')"
if [ $with_table = no ]; then
    say "crash reports (ours) after: $(ours)"
    say "RUN ENDED"
    : > $FLIGHT
    exit 0
fi
# AQ148 (b): the checks' slot goes to the other presets first; the table's held worker joins only after them (below).
printf '%s\n%s\n' $T $P2 > $FLIGHT
# The other presets start once a slot of pyco-script's is free: PRESETS_SLOTS of them (2), against the table's running
# workers while it runs and each of PRESETS_AFTER's logs (our other heavy runs, space-separated, such as the long fuzzes
# on the commit before) not yet at RUN ENDED. AQ88: they had waited on the long fuzzes' end at 02-1, when the table's
# end had freed a slot two hours before.
workers=$(printf '%s\n' "$@" | sed -n 's/^workers://p' | tail -1)
workers=${workers:-3}
(
    slots=${PRESETS_SLOTS:-2}
    if [ "$(slots_in_use $T $workers ${PRESETS_AFTER:-})" -ge "$slots" ]; then
        say "the other presets wait for a slot of pyco-script's $slots: $(slots_in_use $T $workers ${PRESETS_AFTER:-}) in use, by the table and ${PRESETS_AFTER:-no other run}"
        until [ "$(slots_in_use $T $workers ${PRESETS_AFTER:-})" -lt "$slots" ]; do
            sleep 60
        done
    fi
    # AQ148 (c): the slots in use and our footprint at every start.
    say "the other presets begin: $(slots_in_use $T $workers ${PRESETS_AFTER:-}) of pyco-script's $slots slots in use before them; our footprint $(ours_footprint)"
    PRESETS="dev release debug-switch fuzz coverage" PRESETS_GATE=1 bash $TOOLS/presets.sh $V/presets/rest "$TITLE: the other presets, beside the table" > $V/presets/rest/stdout.log 2>&1
    # Their slot to the table's held worker, when the table still has work a second worker can shorten (AQ148 (b)).
    case "$(second_worker $T)" in
        yes) touch $V/table/join_1; say "join_1 made after the presets: pass 1's rows left outlast a base build; $(slots_in_use $T $workers ${PRESETS_AFTER:-}) slots in use; our footprint $(ours_footprint)";;
        columns) touch $V/table/join_1; say "join_1 made after the presets, for the table's columns; $(slots_in_use $T $workers ${PRESETS_AFTER:-}) slots in use; our footprint $(ours_footprint)";;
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
