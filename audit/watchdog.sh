#!/bin/bash
# audit/watchdog.sh: one look for stuck work, for either session's periodic check (CLAUDE.md, "Nothing waits on stuck
# work"). Prints one line per problem, then a summary line; exits 1 when it found a problem.
#   watchdog.sh [--kill] [--limit SECONDS] [--long DIRECTORY SECONDS]... [--limits FILE]... [--quiet-minutes N] [LOG...]
# - an orphan: a Pyco test binary, lldb or debugserver of this project whose parent is launchd, so no runner reads it.
#   With --kill it is killed;
# - a long run: a Pyco test binary running past --limit seconds (default 600), whatever its parent. A binary
#   whose command names a --long DIRECTORY (a long fuzz's scratch directory) is held to that directory's SECONDS,
#   its driver's own bound, so a long fuzz's process within its rate is not reported (2026-11-20: twice, at 972 s
#   and 633 s, of processes that take 13 to 54 minutes). A --limits FILE gives a bound for each process, a line
#   `SECONDS PATH` its driver writes as the process starts, SECONDS the driver's own alarm for it and PATH a path
#   its command names and no other's (005/11 R13); of the paths a command names the longest decides;
# - a quiet log: each LOG given (a run's progress log, named in its RUN BEGINS) not written for --quiet-minutes
#   (default 15) and not ended. A log ends with a line holding "RUN ENDED".
# Only processes whose command names this project's tree or its sessions' scratchpads are looked at.
kill_orphans=0
limit=600
quiet=15
logs=()
long_directories=()
long_limits=()
while [ $# -gt 0 ]; do
    case "$1" in
    --kill) kill_orphans=1 ;;
    --limit) limit=$2; shift ;;
    --long) long_directories+=("$2"); long_limits+=("$3"); shift 2 ;;
    --limits)
        if [ -f "$2" ]; then
            while read -r seconds path; do
                case "$seconds" in ''|*[!0-9]*) continue ;; esac
                [ -n "$path" ] && { long_directories+=("$path"); long_limits+=("$seconds"); }
            done < "$2"
        fi
        shift ;;
    --quiet-minutes) quiet=$2; shift ;;
    *) logs+=("$1") ;;
    esac
    shift
done
# This repository's path and its sessions' scratchpad key, each to its end, so the projects beside it never match.
# Both come from where this script is, so no machine's path is written here: the key is the path with every
# character that is no letter or digit written as a hyphen, as the sessions' scratchpads are named.
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)
escaped=$(printf '%s' "${root#/}" | sed 's/[][\.*^$()+?{}|]/\\&/g')
key=$(printf '%s' "$root" | sed 's/[^A-Za-z0-9]/-/g')
project="$escaped/|$key/"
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
    else
        held=$limit
        longest=0
        for index in "${!long_directories[@]}"; do
            case "$command" in
            *"${long_directories[$index]}"*)
                if [ ${#long_directories[$index]} -gt $longest ]; then
                    longest=${#long_directories[$index]}; held=${long_limits[$index]}
                fi ;;
            esac
        done
        if [ "$age" -gt "$held" ] && [[ "$name" == pyco-* ]]; then
            problems=$((problems + 1))
            echo "LONG RUN pid $pid ($name, ${age}s > ${held}s, parent $ppid): ${command:0:160}"
        fi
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
