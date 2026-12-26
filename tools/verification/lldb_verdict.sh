#!/bin/bash
# tools/verification/lldb_verdict.sh: a suite's verdict from its run under lldb (AQ118: every run of a binary goes under
# `lldb --batch`, so no crash report is written and none can be counted). `lldb_verdict <log> <binary name>`, sourced,
# prints `passed` when lldb saw the process exit with status 0, nothing stopped it ("stop reason ="), and the binary
# printed its summary (`<name>: N cases, ...`); else `FAILED`, with what was missing. A trap, an assert, a sanitizer's
# report (exit status 1) or a run ended by its time limit (no exit, no summary) all fail.
# `bash tools/verification/lldb_verdict.sh self-test` plants each in a program of its own and checks the verdicts; it
# prints `lldb_verdict self-test: passed` or what failed.
lldb_verdict() {
    local log=$1 name=$2 status stops summary
    status=$(grep -oE 'exited with status = -?[0-9]+' "$log" 2>/dev/null | tail -1 | grep -oE -- '-?[0-9]+$')
    stops=$(grep -c 'stop reason =' "$log" 2>/dev/null)
    summary=$(grep -cE "^$name: [0-9]+ cases, [0-9]+ checks, [0-9]+ failed" "$log" 2>/dev/null)
    if [ "$status" = 0 ] && [ "${stops:-0}" = 0 ] && [ "${summary:-0}" -gt 0 ]; then
        echo passed
    else
        echo "FAILED (exit ${status:-none}, stops ${stops:-0}, summary ${summary:-0})"
    fi
}
if [ "${BASH_SOURCE[0]}" = "$0" ] && [ "${1:-}" = self-test ]; then
    D=$(mktemp -d)
    failed=0
    plant() {
        local name=$1 body=$2 expected=$3
        printf '#include <stdio.h>\nint main(void) { %s }\n' "$body" > $D/$name.c
        cc -o $D/$name $D/$name.c 2>/dev/null || { echo "lldb_verdict self-test: FAILED: $name did not build"; failed=1; return; }
        perl -e 'setpgrp(0,0); alarm 60; exec @ARGV' lldb --batch -o run -k "bt 6" -k "process kill" -k quit -- $D/$name < /dev/null > $D/$name.log 2>&1
        local verdict
        verdict=$(lldb_verdict $D/$name.log $name)
        [ "${verdict%% *}" = "$expected" ] || { echo "lldb_verdict self-test: FAILED: $name gave $verdict, not $expected"; failed=1; }
    }
    plant passing 'printf("passing: 1 cases, 1 checks, 0 failed\n"); return 0;' passed
    plant trapping 'printf("trapping: 1 cases, 1 checks, 0 failed\n"); __builtin_trap();' FAILED
    plant failing 'printf("failing: 1 cases, 1 checks, 1 failed\n"); return 1;' FAILED
    plant unsummed 'return 0;' FAILED
    rm -rf $D
    [ $failed = 0 ] && echo "lldb_verdict self-test: passed"
    exit $failed
fi
