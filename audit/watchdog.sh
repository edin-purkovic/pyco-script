#!/bin/bash
# audit/watchdog.sh: one look for stuck work, for either session's periodic check (CLAUDE.md, "Nothing waits on stuck
# work"). Prints one line per problem, then a summary line; exits 1 when it found a problem.
#   watchdog.sh [--kill] [--limit SECONDS] [--quiet-minutes N] [LOG...]
# - an orphan: a Pyco test binary, lldb or debugserver of this project whose parent is launchd, so no runner reads it.
#   With --kill it is killed;
# - a long run: a Pyco test binary running past --limit seconds (default 600), whatever its parent;
# - a quiet log: each LOG given (a run's progress log, named in its RUN BEGINS) not written for --quiet-minutes
#   (default 15) and not ended. A log ends with a line holding "RUN ENDED".
# Only processes whose command names this project's tree or its sessions' scratchpads are looked at.
kill_orphans=0
limit=600
quiet=15
logs=()
while [ $# -gt 0 ]; do
    case "$1" in
    --kill) kill_orphans=1 ;;
    --limit) limit=$2; shift ;;
    --quiet-minutes) quiet=$2; shift ;;
    *) logs+=("$1") ;;
    esac
    shift
done
# This repository's path and its sessions' scratchpad key, each to its end, so the other projects beside it in
# pyco-development never match.
project='path/to/pyco-script/|-path-to-pyco-script/'
problems=0
# etime is [[dd-]hh:]mm:ss
seconds() {
    echo "$1" | awk -F'[-:]' '{ n = NF; s = $n + 60 * $(n - 1); if (n >= 3) s += 3600 * $(n - 2); if (n >= 4) s += 86400 * $(n - 3); print s }'
}
while read -r pid ppid etime command; do
    [ -z "$pid" ] && continue
    echo "$command" | grep -q -E "$project" || continue
    name=$(basename "${command%% *}")
    case "$name" in
    pyco-*-tests | pyco-*-check | lldb | debugserver | mod-driver* | time-driver* | render-driver*) ;;
    *) continue ;;
    esac
    age=$(seconds "$etime")
    if [ "$ppid" = "1" ]; then
        problems=$((problems + 1))
        if [ $kill_orphans = 1 ]; then
            kill -9 "$pid" 2>/dev/null && echo "ORPHAN KILLED pid $pid ($name, ran ${age}s): ${command:0:160}" || echo "ORPHAN pid $pid could not be killed: ${command:0:160}"
        else
            echo "ORPHAN pid $pid ($name, ran ${age}s): ${command:0:160}"
        fi
    elif [ "$age" -gt "$limit" ] && [[ "$name" == pyco-* ]]; then
        problems=$((problems + 1))
        echo "LONG RUN pid $pid ($name, ${age}s > ${limit}s, parent $ppid): ${command:0:160}"
    fi
done < <(ps -axo pid=,ppid=,etime=,command=)
now=$(date +%s)
for log in "${logs[@]}"; do
    if [ ! -f "$log" ]; then
        problems=$((problems + 1))
        echo "NO LOG $log"
        continue
    fi
    if tail -n 3 "$log" | grep -q 'RUN ENDED'; then
        continue
    fi
    age=$(( (now - $(stat -f %m "$log")) / 60 ))
    if [ "$age" -ge "$quiet" ]; then
        problems=$((problems + 1))
        echo "QUIET LOG $log: no line for ${age} min. Last: $(tail -n 1 "$log" | cut -c1-140)"
    fi
done
if [ $problems = 0 ]; then
    echo "watchdog: ok"
    exit 0
fi
echo "watchdog: $problems problem(s)"
exit 1
