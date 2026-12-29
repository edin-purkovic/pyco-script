#!/bin/bash
# tools/verification/presets.sh: the presets, each from an empty build directory, after the preflight on the tree
# itself (the column check; nothing is built past a failure): configure, build with -j 4, every suite under lldb with a
# time limit and --case-times, the VM suite's figures, the parser's, the checker's, the builder's and codegen's stacks
# at the nesting limit, then ctest. debug, dev, release, sanitize, then debug-switch (plans/003 09 R1), which runs the
# suites linking vm::run, from nm, and their ctest entries, then fuzz (plans/003 10 R16), then coverage's one entry.
# One preset at a time, alone (CLAUDE.md: they time things); or, as verify.sh runs the other presets in two halves at
# once (AQ339), PRESETS_LIMIT=2 lets the `presets` group hold two slots, and PRESETS_SHARED=1 marks a suite that failed
# while sharing by a load mark or a growth ratio alone: its `<preset> <suite>` goes to rerun_alone.txt in the log
# directory, and verify.sh runs it alone before it counts (CLAUDE.md, the second amendment of 2026-11-03).
# PRESETS_BUILT="<preset> ..." names the presets whose build directory this verification has made already on this tree,
# from empty: each is configured and built where it stands, so only what is left is built. CTEST_DONE=<regex> leaves out
# of ctest the entries this verification has run already on this tree and seen pass, said in the log. verify.sh gives
# both, for the entry it runs first (`SUITES=" " CTEST_REGEX=<regex>` runs a preset's entries and no suite).
# PRESETS_CARRY=<store> carries a suite whose code is the same as at the store's passed run (presets_carry.py, AQ72's
# comparison: plans/005-data 12's "Narrowed", 11 R13), its line `<suite>: CARRIED from <label> (...): passed`, and
# PRESETS_STORE=<store> records each suite's entry and verdict, so the next presets run may carry from this one.
# Usage: bash tools/verification/presets.sh <log directory> <title> [suite argument...], e.g. --case-seconds=0.
# SUITES="api ..." runs those suites alone, without the stacks, and CTEST_REGEX limits ctest to its entries.
# PRESETS="debug" or PRESETS="dev ... coverage" runs those presets alone, in the order above (verify.sh's two parts:
# the debug preset is the table's gate, the others run beside the table, design §10). Each preset, its build, suites and
# ctest, holds one slot of pyco-script's gate (gate.py, AQ159, group `presets`, one at a time): taken before its build,
# at memory pressure level 1 with swap not grown since a reading a minute old, beside every other heavy run of ours,
# and given back when its ctest ends; each wait said. Its build names its directory by its absolute path, so the gate
# sees it by path too.
# The log directory holds every log, the summary as presets.log; build/<preset> is the repository's own. Each suite's
# verdict is lldb's (lldb_verdict.sh, AQ118: under lldb no crash report is written): `  <suite>: passed` or
# `  <suite>: FAILED (...)` before its lines. Crash reports are still counted by our binaries' exact names, for a run
# outside lldb (ctest's entries, until their launcher).
source "$(dirname "$0")/lldb_verdict.sh"
set -u
mkdir -p "$1" || exit 1
LOGS=$(cd "$1" && pwd); TITLE="$2"; shift 2; extra=("$@")
cd "$(dirname "$0")/../.." || exit 1
if ! python3 -I tools/verification/preflight.py "$PWD" > "$LOGS/preflight.log" 2>&1; then
    cat "$LOGS/preflight.log"
    echo "the preflight failed: no run"
    exit 1
fi
stamp() { while IFS= read -r line; do echo "$(date '+%Y-%m-%d %H:%M:%S') $line"; done; }
# CLAUDE.md, "Nothing waits on stuck work": each run in a process group of its own, and any process of its binary left
# behind, which debugserver starts in another group, killed by path and counted: its full path in this tree, anchored,
# so no other project's process of the same name is ever matched (CLAUDE.md, pyco-62's rule at 10-3-2).
# The ctest entries left out (AQ258's line, worded by entries at AQ261's cut): those `whole` names, within `regex`
# when one is given, counted from ctest's own list, since a suite run above need not be a ctest entry (benchmark).
left_out() {
    ctest --preset "$1" -N -R "$2" 2>/dev/null | sed -n 's/^ *Test *#[0-9]*: //p' | { if [ -n "$3" ]; then grep -E "$3"; else cat; fi; } | grep -c .
}

# AQ333: ctest's whole output, a failed entry's own lines with it (--output-on-failure), to <preset>-ctest.log, and
# its summary lines alone, ctest's own (an entry's status, the count, the failed list), for the summary.
ctest_summary() {
    grep -E '^ *[0-9]+/[0-9]+ Test +#[0-9]+: .*\*\*\*|^[0-9]+% tests passed|^[[:space:]]+[0-9]+ - .* \([A-Za-z ]+\)$' "$1" | tr '\n' ' '
}

# ctest's entries of a preset, `-R <include>` (none: every one) and `-E <exclude>`, into <preset>-ctest.log, each entry
# whose program and inputs are its stored passed run's carried and left out (AQ360, ctest_carry.py), the rest run; the
# store given the run's passed entries and the carried ones. When every entry carries, no ctest runs, and its line says
# so in the form verify.sh reads.
ctest_run() {
    local preset=$1 include=$2 exclude=$3 lines="" carried="" all
    if [ -n "${CTEST_DONE:-}" ]; then
        echo "  ctest leaves out $(left_out "$preset" "$CTEST_DONE" "${include:-.}") entries this verification ran first, passed: $CTEST_DONE"
        exclude="($exclude)|($CTEST_DONE)"
    fi
    if [ -n "${PRESETS_CARRY:-}" ]; then
        lines=$(python3 -I tools/verification/ctest_carry.py check "$PRESETS_CARRY" "build/$preset" "$preset" "$include" "$exclude")
        carried=$(echo "$lines" | sed -n 's/^exclude //p')
        echo "  ctest carried $(echo "$lines" | grep -c '^carried ') entries (AQ360); runs: $(echo "$lines" | grep '^runs ' | sed 's/^runs //' | tr '\n' ';')"
    fi
    all=$exclude
    [ -n "$carried" ] && all="($exclude)|($carried)"
    # Every entry carried only when the check ran to its end (its `exclude` line) and carried one at least, so a check
    # that failed runs every entry.
    if echo "$lines" | grep -q '^exclude ^' && ! echo "$lines" | grep -q '^runs '; then
        printf '100%% tests passed, 0 tests failed out of 0\nevery entry carried (AQ360)\n' > "$LOGS/$preset-ctest.log"
    else
        ctest --preset "$preset" ${include:+-R "$include"} -E "$all" --output-on-failure > "$LOGS/$preset-ctest.log" 2>&1
    fi
    if [ -n "${PRESETS_STORE:-}" ]; then
        echo "$lines" | python3 -I tools/verification/ctest_carry.py record "$PRESETS_STORE" "build/$preset" "$preset" "$include" "$exclude" "$LOGS/$preset-ctest.log" "$TITLE"
    fi
}

reap() {
    path="$PWD/$1"
    left=$(pgrep -f "^$path" | wc -l | tr -d ' ')
    [ "$left" != "0" ] && pkill -9 -f "^$path" && echo "  $left process(es) of $path left behind, killed"
    return 0
}
# The summary, each line stamped, to stdout and to presets.log in the log directory, so its figures are in a file.
exec > >(stamp | tee -a "$LOGS/presets.log") 2>&1
chosen=" ${PRESETS:-debug dev release sanitize debug-switch fuzz coverage} "
echo "RUN BEGINS: the presets,$chosen$TITLE, this log; $(tail -1 "$LOGS/preflight.log"); suites given --case-times ${extra[*]:-}"
echo "crash reports before: $(ls ~/Library/Logs/DiagnosticReports 2>/dev/null | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-')"
# The gate's slot for the preset running, the claim's path while one is held; the gate's waits go to presets.log.
GATE=$(python3 -I "$PWD/tools/verification/installed_gate.py")  # the installed gate (AQ338), else the tree's
claim=""
give() {
    [ -n "$claim" ] && python3 -I "$GATE" release "$claim"
    claim=""
}
take() {
    give
    claim=$(python3 -I "$GATE" acquire "the $1 preset" presets "${PRESETS_LIMIT:-1}" $$ "$LOGS/presets.log") || { echo "$1: the gate failed"; exit 1; }
}
trap give EXIT
# Whether a suite's log failed by a load mark or a growth ratio alone (AQ339): every FAIL line a time limit or a growth
# ratio's; or, with none, a stop by SIGALRM or SIGKILL, or no summary and no other stop. A crash or any other FAIL is not.
load_or_growth_only() {
    local log=$1 fails
    fails=$(grep -E '^FAIL ' "$log")
    if [ -n "$fails" ]; then
        ! echo "$fails" | grep -qvE 'past its|passed its time limit|TIMED OUT|not linear'
        return $?
    fi
    grep -qE 'stop reason = signal (SIGALRM|SIGKILL)' "$log" && return 0
    grep -q 'stop reason' "$log" && return 1
    ! grep -qE 'pyco-script-[a-z-]+-tests: [0-9]+ cases' "$log"
}
for preset in debug dev release sanitize debug-switch fuzz; do
    [[ "$chosen" == *" $preset "* ]] || continue
    take "$preset"
    [[ " ${PRESETS_BUILT:-} " == *" $preset "* ]] || rm -rf "build/${preset:?}"
    if ! cmake --preset "$preset" > "$LOGS/$preset-configure.log" 2>&1; then
        echo "$preset: configure failed"
        continue
    fi
    if ! cmake --build "$PWD/build/$preset" -j 4 > "$LOGS/$preset-build.log" 2>&1; then
        echo "$preset: build failed: $(grep -m1 'error:' "$LOGS/$preset-build.log")"
        continue
    fi
    echo "$preset: built with $(grep -c 'warning:' "$LOGS/$preset-build.log") warnings; $(grep -c 'Built target pyco-script-dependency-check' "$LOGS/$preset-build.log") dependency check; $(grep -c 'Built target pyco-script-column-check' "$LOGS/$preset-build.log") column check"
    suites="${SUITES:-runner core source diagnostics syntax semantic ir bytecode codegen spec vm api generator benchmark fuzzer}"
    regex="${CTEST_REGEX:-.}"
    if [ "$preset" = "debug-switch" ]; then
        # CLAUDE.md, a0351ec: debug-switch differs from debug in the VM's dispatch alone, so it runs the suites whose
        # binary links vm::run, from nm, and their ctest entries.
        linked=""
        for suite in $suites; do
            nm -C "build/$preset/bin/pyco-script-$suite-tests" 2>/dev/null | grep -q -E ' [Tt] pyco_script::vm::run\(' && linked="$linked $suite"
        done
        suites="${linked# }"
        regex="pyco-script-($(echo $suites | tr ' ' '|'))"
        echo "  the suites linking vm::run: $suites"
    fi
    for suite in $suites; do
        # A suite the store does not carry says why, the first field that differed (AQ360: sanitize's suites ran at
        # 005-11-2c, every object differing by its tree's root, and the log said nothing).
        carried=""
        if [ -n "${PRESETS_CARRY:-}" ] && ! carried=$(python3 -I tools/verification/presets_carry.py check "$PRESETS_CARRY" "build/$preset" "$preset" "$suite" --case-times ${extra[@]+"${extra[@]}"}); then
            echo "  $suite: not carried: $carried"
            carried=""
        fi
        if [ -n "$carried" ]; then
            echo "  $suite: $carried"
            if [ -n "${PRESETS_STORE:-}" ]; then
                python3 -I tools/verification/presets_carry.py record-carried "$PRESETS_STORE" "$PRESETS_CARRY" "build/$preset" "$preset" "$suite" "$(echo "$carried" | sed -E 's/^CARRIED from (.*) \(alike.*$/\1/')" --case-times ${extra[@]+"${extra[@]}"}
            fi
            continue
        fi
        # Three hours on the clock, for a launch that hangs: a case past its limit is the runner's to end (run_suite.sh).
        perl -e 'setpgrp(0, 0); alarm shift; exec @ARGV' 10800 lldb --batch -o "process launch -X false" -k "bt 6" -k "process kill" -k quit -- "build/$preset/bin/pyco-script-$suite-tests" --case-times ${extra[@]+"${extra[@]}"} < /dev/null > "$LOGS/$preset-$suite.log" 2>&1
        line=$(grep -E "^FAIL|pyco-script-$suite-tests: [0-9]+ cases|pyco-script-$suite-tests: peak memory |pyco-script-$suite-tests: 464|stop reason|PYCO_SCRIPT_ASSERT|past its" "$LOGS/$preset-$suite.log" | head -9 | tr '\n' ' ')
        verdict=$(lldb_verdict "$LOGS/$preset-$suite.log" "pyco-script-$suite-tests")
        echo "  $suite: $verdict: $line"
        if [ -n "${PRESETS_STORE:-}" ]; then
            python3 -I tools/verification/presets_carry.py record "$PRESETS_STORE" "build/$preset" "$preset" "$suite" "$verdict" "$TITLE" --case-times ${extra[@]+"${extra[@]}"}
        fi
        if [ "${PRESETS_SHARED:-}" = 1 ] && [[ "$verdict" == FAILED* ]] && load_or_growth_only "$LOGS/$preset-$suite.log"; then
            echo "$preset $suite" >> "$LOGS/rerun_alone.txt"
            echo "  $suite: failed while sharing by a load mark or a growth ratio alone: it reruns alone before it counts (AQ339)"
        fi
        # A case past half the preset's limit, said by the runner under --case-times (AQ220), repeated here so a
        # half's checks show it before a stage's presets find a case past the whole limit.
        grep 'NEARING ITS LIMIT' "$LOGS/$preset-$suite.log" | sed "s/^/  $suite: /"
        reap "build/$preset/bin/pyco-script-$suite-tests"
    done
    # AQ258: ctest's entry for a suite run whole is that suite again (tests/CMakeLists.txt's add_test of each target),
    # so it leaves out the whole runs of the suites run above and keeps every other entry; the entries stay in CMake
    # for a person's ctest. Its count on a line of its own, since verify.sh reads the ctest line as it ends.
    whole="^pyco-script-($(echo $suites | tr ' ' '|'))-tests\$"
    if [ -n "${SUITES:-}" ] || [ "$preset" = "debug-switch" ]; then
        for binary in build/$preset/bin/pyco-script-*-tests; do reap "$binary"; done
        ctest_run "$preset" "$regex" "$whole"
        echo "  ctest: $(ctest_summary "$LOGS/$preset-ctest.log")"
        echo "  ctest left out $(left_out "$preset" "$whole" "$regex") entries, the whole runs of suites run above"
        continue
    fi
    # A carried suite wrote no log this run; its figures are its carrying run's.
    if [ -f "$LOGS/$preset-generator.log" ]; then
        grep -E "the generator.s census|slowest|hang bound" "$LOGS/$preset-generator.log" | head -4 | cut -c1-400 | sed "s/^/  generator: /"
    fi
    if [ -f "$LOGS/$preset-vm.log" ]; then
        grep -E "dispatches by|rows of|refusal sweep|stack from|fib\(30\)|float environment" "$LOGS/$preset-vm.log" | sed 's/^/  vm: /'
    fi
    stack=$(perl -e 'setpgrp(0, 0); alarm shift; exec @ARGV' 600 lldb --batch -o "process launch -X false" -k "bt 6" -k "process kill" -k quit -- "build/$preset/bin/pyco-script-semantic-tests" checker_stack_at_the_nesting_limit < /dev/null 2>&1 | grep -iE 'stack|bytes|stop reason' | grep -v '^(lldb)\|Process' | head -3 | tr '\n' ' ')
    echo "  stack: $stack"
    stack=$(perl -e 'setpgrp(0, 0); alarm shift; exec @ARGV' 600 lldb --batch -o "process launch -X false" -k "bt 6" -k "process kill" -k quit -- "build/$preset/bin/pyco-script-ir-tests" builder_stack_at_the_nesting_limit < /dev/null 2>&1 | grep -iE 'stack|bytes|stop reason' | grep -v '^(lldb)\|Process' | head -3 | tr '\n' ' ')
    echo "  builder stack: $stack"
    stack=$(perl -e 'setpgrp(0, 0); alarm shift; exec @ARGV' 600 lldb --batch -o "process launch -X false" -k "bt 6" -k "process kill" -k quit -- "build/$preset/bin/pyco-script-syntax-tests" parser_stack_at_the_nesting_limit < /dev/null 2>&1 | grep -iE 'stack|bytes|stop reason' | grep -v '^(lldb)\|Process' | head -3 | tr '\n' ' ')
    echo "  parser stack: $stack"
    stack=$(perl -e 'setpgrp(0, 0); alarm shift; exec @ARGV' 600 lldb --batch -o "process launch -X false" -k "bt 6" -k "process kill" -k quit -- "build/$preset/bin/pyco-script-codegen-tests" codegen_stack_at_the_nesting_limit < /dev/null 2>&1 | grep -iE 'stack|bytes|stop reason|FAIL' | grep -v '^(lldb)\|Process' | head -3 | tr '\n' ' ')
    echo "  codegen stack: $stack"
    for binary in build/$preset/bin/pyco-script-*-tests; do reap "$binary"; done
    ctest_run "$preset" "" "$whole"
    echo "  ctest: $(ctest_summary "$LOGS/$preset-ctest.log")"
    echo "  ctest left out $(left_out "$preset" "$whole" "") entries, the whole runs of suites run above"
done
give
# The coverage preset's one entry (plans/003 10 R5), from an empty build directory too.
if [[ "$chosen" != *" coverage "* ]]; then
    :
elif take coverage && rm -rf build/coverage && cmake --preset coverage > "$LOGS/coverage-configure.log" 2>&1 && cmake --build "$PWD/build/coverage" -j 4 > "$LOGS/coverage-build.log" 2>&1; then
    ctest --preset coverage > "$LOGS/coverage-ctest.log" 2>&1
    grep -E "pyco_script coverage|pyco-script-coverage-codes|tests passed|tests failed" "$LOGS/coverage-ctest.log" | sed 's/^[0-9]*: //; s/^-- //; s/^/  coverage: /'
else
    echo "coverage: configure or build failed: $(grep -m1 -E 'error:|CMake Error' "$LOGS/coverage-build.log" "$LOGS/coverage-configure.log")"
fi
give
echo "cases nearing their limit: $(cat "$LOGS"/*-*.log 2>/dev/null | grep -c 'NEARING ITS LIMIT')"
echo "crash reports after: $(ls ~/Library/Logs/DiagnosticReports 2>/dev/null | grep -cE '^pyco-script-(runner|core|source|diagnostics|syntax|semantic|ir|bytecode|codegen|spec|vm|api|generator|benchmark|fuzzer|coverage-codes|dependency-check|column-check|config-override-check|float-tables)(-tests|-tests-switch)?-[0-9]{4}-')"
echo "RUN ENDED"
