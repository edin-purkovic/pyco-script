#!/bin/bash
# tools/verification/snapshot.sh: a snapshot, cut against the HEAD given: every file changed against it and every new
# one, the auditor's files excluded (plans/, CLAUDE.md, .gitignore and audit/; AQ342: a changed audit/watchdog.sh was
# swept into 005-10-2b's tar) and each one of them changed or new named, as snapshots/<name>.tar, its manifest
# snapshots/<name>.sha256 and the diff snapshots/<name>.diff; the files deleted against HEAD (none expected) named, their
# removal in the diff, since a tar holds no deletion; the tar unpacked into a fresh directory and checked against the
# manifest; and the sources hash, each file of the hashed set in LC_ALL=C order, as the notes give it.
# The dispatch check (AQ285, AQ286): when the cut changes a file the VM's object is built from (vm.cpp and every file
# its compile reads, from the dependency file of build/dev's last build of it, else anything under pyco-script/; or the
# build's CMake files), it builds that object with dev's and with release's flags in a copy of HEAD with the cut's files
# over it, runs dispatch_check.py on each (release with its --copied-most bound) through ctest's entry, and on release
# handler_check.py too through its entry (AQ301: the hot handlers held to dd85112's table), and writes the figures at
# the top of snapshots/<name>.md, under its title, so a note never says the VM is unchanged without them. On the same
# copy, run_tokens.py holds the run's vm.cpp token for token against HEAD's (R25, R28), its differences only in the
# declarations the cut's own allowance names: a whole cut it fails is refused, its result and hunks put in the note.
# A figure that does not hold is checked again on HEAD's own object: the cut is refused unless HEAD's does not hold
# either and the cut is no worse on each count, its dispatches through a copy of pc and its handlers past the table,
# both figures then given and the note saying so. A reading cut (`reading`) runs both checks and writes both figures, held or NOT HELD, and is never refused.
# (005-08-1: a whole cut that left vm.cpp alone ran no check, and release's figure had been 275 of 557 against the
# bound 24 since the reading cut; 005-08-1c: the fix of a defect on such a base, the auditor's ruling on AQ286.) Write
# the note before the cut, since the figures go into it.
# The cut's bytes are taken first, once, into the scratch directory, and every check's copy is made from that tar: what
# is checked is what is cut, however long a check waits for its slot, and the tree is free from the line `bytes taken`
# on (but for this tool's own files, which the run still reads). A reading cut is put in snapshots/ there and then, so
# its reading begins while its checks wait, and its figures follow into the note; a whole one once every check holds.
# Usage: bash tools/verification/snapshot.sh <name, e.g. 004-00> <the HEAD it is cut against> <scratch directory>
#   [reading]
# The scratch directory holds the hash lists, the unpacked copy and the dispatch check's copy and logs. A whole cut
# installs the tree's gate last (gate.py install, AQ338). Before anything, format_check.py holds the saved format's version
# to its fingerprint against HEAD's (AQ378): a cut that changes the fingerprint and not the version is refused. Then the
# preflight, its ctest entries included (AQ596).
set -u
export LC_ALL=C
NAME=$1
HEAD_GIVEN=$2
READING=${4:-}
[ -z "$READING" ] || [ "$READING" = reading ] || { echo "the fourth argument is \`reading\` or nothing"; exit 1; }
mkdir -p "$3" || exit 1
D=$(cd "$3" && pwd)
cd "$(dirname "$0")/../.." || exit 1
REPO=$PWD
head=$(git rev-parse HEAD)
[ "$head" = "$(git rev-parse "$HEAD_GIVEN")" ] || { echo "HEAD is $head, not $HEAD_GIVEN"; exit 1; }
[ -z "$(git diff --cached --name-only)" ] || { echo "something is staged"; exit 1; }
changed=$(git diff --name-only --diff-filter=d HEAD -- . ':(exclude)plans' ':(exclude)CLAUDE.md' ':(exclude).gitignore' ':(exclude)audit' | sort)
deleted=$(git diff --name-only --diff-filter=D HEAD -- . ':(exclude)plans' ':(exclude)CLAUDE.md' ':(exclude).gitignore' ':(exclude)audit' | sort)
added=$(git ls-files --others --exclude-standard -- . ':(exclude)plans' ':(exclude)CLAUDE.md' ':(exclude).gitignore' ':(exclude)audit' | sort)
# The auditor's files changed or new against HEAD, left out of the cut and named (AQ342), so the auditor commits them.
auditors=$( (git diff --name-only HEAD -- plans CLAUDE.md .gitignore audit; git ls-files --others --exclude-standard -- plans CLAUDE.md .gitignore audit) | sort -u)
echo "left out, the auditor's: $(echo $auditors | grep . || echo none)"
files=$(printf '%s\n' $changed $added | sort)
echo "$(echo "$changed" | grep -c .) changed, $(echo "$added" | grep -c .) new, $(echo "$deleted" | grep -c .) deleted"
echo "deleted: $(echo $deleted)"
# The saved format's version against its fingerprint first (AQ378, 006/01 R4): a cut whose block.h records another
# fingerprint than HEAD's and the same `_VERSION` is refused, whatever its kind, so no change of a saved program's meaning
# keeps its version.
git show HEAD:pyco-script/src/bytecode/block.h > "$D/base_block.h" 2>/dev/null || : > "$D/base_block.h"
format=$(python3 -I tools/verification/format_check.py pyco-script/src/bytecode/block.h "$D/base_block.h")
echo "$format"
case "$format" in
    "format: held"*) ;;
    *) echo "the saved format's version does not follow its fingerprint: the cut is refused"; exit 1 ;;
esac
# Every ctest entry that reads the sources and needs no program (AQ596: 006-05-1 was cut with two of them failing on
# every preset): a whole cut that fails one is refused, and a reading cut says it.
entries=$(python3 -I tools/verification/preflight.py . entries)
echo "$entries" | grep -v "^preflight: .* open sites"
case "$entries" in
    *"PREFLIGHT PASSED"*) ;;
    *) [ "$READING" = reading ] || { echo "the preflight failed: the cut is refused"; exit 1; } ;;
esac
# The bytes, before anything waits: the manifest, the tar and the diff, the tar unpacked and held to the manifest.
B=$D/cut_$NAME
rm -rf "${B:?}" && mkdir -p "$B/unpacked" || exit 1
shasum -a 256 $files > "$B/$NAME.sha256"
find pyco-script tests cmake benchmarks examples docs/language CMakeLists.txt CMakePresets.json -type f ! -name .DS_Store | sort | xargs shasum -a 256 > "$D/sources_$NAME.sha"
{
    echo "# Diff of snapshot $NAME against HEAD $head"
    git diff HEAD -- $changed $deleted
    for path in $added; do git diff --no-index /dev/null "$path"; done
} > "$B/$NAME.diff"
COPYFILE_DISABLE=1 tar -cf "$B/$NAME.tar" $files && tar -xf "$B/$NAME.tar" -C "$B/unpacked" || { echo "the tar could not be made: the cut is refused"; exit 1; }
owed=$(wc -l < "$B/$NAME.sha256" | tr -d ' ')
checked=$(cd "$B/unpacked" && shasum -a 256 -c "$B/$NAME.sha256" | grep -c ': OK$')
echo "unpacked and checked: $checked of $owed"
[ "$checked" = "$owed" ] || { echo "the tree changed while its bytes were taken: the cut is refused"; exit 1; }
echo "sources: $(wc -l < "$D/sources_$NAME.sha" | tr -d ' ') files, together $(shasum -a 256 "$D/sources_$NAME.sha" | cut -d' ' -f1)"
echo "bytes taken: the tar $(shasum -a 256 "$B/$NAME.tar" | cut -d' ' -f1), $(tar -tf "$B/$NAME.tar" | wc -l | tr -d ' ') files"
echo "manifest: $(shasum -a 256 "$B/$NAME.sha256" | cut -d' ' -f1)"
echo "diff: $(wc -l < "$B/$NAME.diff" | tr -d ' ') lines, $(shasum -a 256 "$B/$NAME.diff" | cut -d' ' -f1)"
echo "head: $head"
_put_in_snapshots() {
    local kind
    for kind in tar sha256 diff; do
        cp "$B/$NAME.$kind" "snapshots/$NAME.$kind" || { echo "snapshots/$NAME.$kind could not be written"; exit 1; }
    done
    echo "in snapshots/: $NAME.tar, $NAME.sha256 and $NAME.diff"
}
[ "$READING" != reading ] || _put_in_snapshots
# A note this tool wrote into before (a refused cut run again) loses the figures it holds at its top, so each run's
# stand there alone (AQ396: 006-01-2's note held the dispatch and exhaustive paragraphs three times). Its sections are
# the paragraphs under the title that begin with one of its four headers, a dispatch paragraph's `- dev:` and
# `- release:` lines included, and the run tokens' hunks, a fenced block with no blank line; the note's own text after
# them is kept as it is.
if [ -s "snapshots/$NAME.md" ]; then
    python3 -I - "snapshots/$NAME.md" <<'PYTHON' || exit 1
import sys
path = sys.argv[1]
lines = open(path, encoding="utf-8").read().split("\n")
headers = ("**The dispatch check** (snapshot.sh", "**The run tokens** (snapshot.sh", "**The exhaustive runs** (snapshot.sh", "**The handler rows** (snapshot.sh")
at = 1
while True:
    probe = at
    while probe < len(lines) and lines[probe] == "":
        probe += 1
    if probe >= len(lines) or not lines[probe].startswith(headers):
        break
    at = probe + 1
    while at < len(lines):
        if lines[at] == "":
            after = at + 1
            while after < len(lines) and lines[after] == "":
                after += 1
            if after < len(lines) and lines[after].startswith(("- dev:", "- release:")):
                at = after
                continue
            break
        at += 1
kept = lines[:1] + lines[at:]
open(path, "w", encoding="utf-8").write("\n".join(kept))
PYTHON
fi
# The dispatch check next, so a refused cut writes no snapshot.
depfile=build/dev/CMakeFiles/pyco-script-vm.dir/pyco-script/src/vm/vm.cpp.o.d
if [ -s "$depfile" ]; then
    vm_reads=$(python3 -I - "$depfile" "$REPO" <<'PYTHON'
import os, sys
text = open(sys.argv[1]).read().replace('\\\n', ' ')
repo = os.path.realpath(sys.argv[2])
for word in text.split(':', 1)[1].split():
    path = os.path.realpath(word)
    if path.startswith(repo + os.sep):
        print(os.path.relpath(path, repo))
PYTHON
)
    vm_source="the dependency file of build/dev's VM object"
else
    vm_reads=$(printf '%s\n' $files $deleted | grep -E '^pyco-script/' || true)
    vm_source="anything under pyco-script/, build/dev holding no dependency file of the VM's object"
fi
vm_inputs=$(printf '%s\n' $files $deleted | grep -E '^cmake/|^CMakeLists\.txt$|^CMakePresets\.json$|/CMakeLists\.txt$' || true)
vm_inputs=$(printf '%s\n' $vm_inputs $(printf '%s\n' $files $deleted | grep -Fxf <(printf '%s\n' $vm_reads pyco-script/src/vm/vm.cpp) || true) | sort -u | grep . || true)
# _dispatch <tree> <label> <logs prefix> <preset>: the VM's object of <tree> built with <preset>'s flags and checked,
# on release by the handler check as well; prints "held|NOT <copied>:<handlers past the table> <figure>", the
# out-of-line functions' cases past the table counted with the handlers. A tree whose release has no handler entry (a
# HEAD before AQ301) counts none past it.
_dispatch() {
    if ! (cd "$1" && cmake --preset $4 > "$3_configure_$4.log" 2>&1) ||
        ! bash tools/verification/gated.sh "$D/gate_$NAME.log" "$NAME's $2 $4 VM object (dispatch check)" dev 2 cmake --build "$1/build/$4" -j 4 --target pyco-script-vm-stamp > "$3_build_$4.log" 2>&1; then
        echo "unbuilt"
        return
    fi
    local entries='^pyco-script-(charging-)?dispatch-check$'
    [ "$4" != release ] || entries='^pyco-script-((charging-)?dispatch|handler)-check$'
    (cd "$1/build/$4" && perl -e 'alarm 120; exec @ARGV' ctest -V -R "$entries" > "$3_check_$4.log" 2>&1)
    local figure count handlers past
    figure=$(grep -oE '[0-9]+ of [0-9]+ dispatches through a copy of pc' "$3_check_$4.log" | head -1)
    count=$(echo "$figure" | cut -d' ' -f1)
    handlers=$(grep -oE '[0-9]+ handlers within the table: [^;]*' "$3_check_$4.log" | head -1)
    past=$(echo "$handlers" | grep -oE '[0-9]+ past it' | cut -d' ' -f1)
    [ -n "$handlers" ] && figure="$figure; $handlers"
    # The out-of-line functions' line (AQ309, R18), its past count added to the handlers', so a cut is no worse on it.
    local out_of_line out_past
    out_of_line=$(grep -oE '[0-9]+ out-of-line function\(s\) \([^)]*\) and [0-9]+ case\(s\) within the table: [^;]*' "$3_check_$4.log" | head -1)
    out_past=$(echo "$out_of_line" | grep -oE '[0-9]+ past it' | cut -d' ' -f1)
    if [ -n "$out_of_line" ]; then
        figure="$figure; $out_of_line"
        [ -z "$past" ] || [ "$past" = "?" ] || past=$((past + ${out_past:-0}))
    fi
    # _execute's start (AQ340), where the check gives it (a HEAD before AQ340 does not).
    local aligned
    aligned=$(grep -oE '_execute at 0x[0-9a-f]+, its section [0-9]+-aligned' "$3_check_$4.log" | head -1)
    [ -z "$aligned" ] || figure="$figure; $aligned"
    # The VM that charges, held by its own entry (plans/007-boundary 06; a HEAD before it has none).
    local charging
    charging=$(grep -E 'the VM that charges: ' "$3_check_$4.log" | grep -oE '[0-9]+ of [0-9]+ dispatches through a copy of pc' | head -1)
    [ -z "$charging" ] || figure="$figure; the VM that charges: $charging"
    if [ "$4" = release ] && [ -z "$handlers" ] && grep -q 'pyco-script-handler-check' "$3_check_$4.log"; then
        past="?"
    fi
    if grep -qE '100% tests passed, 0 tests failed out of [0-9]+' "$3_check_$4.log" && [ -n "$count" ]; then
        echo "held ${count}:${past:-0} $figure"
    else
        echo "NOT ${count:-?}:${past:-0} $figure"
    fi
}
if [ -n "$vm_inputs" ]; then
    C=$D/dispatch_$NAME
    rm -rf "${C:?}" && mkdir -p "$C/tree" || exit 1
    git archive HEAD | tar -x -C "$C/tree" && tar -xf "$B/$NAME.tar" -C "$C/tree" || { echo "the dispatch check's copy could not be made: the cut is refused"; exit 1; }
    for path in $deleted; do rm -f "$C/tree/$path"; done
    refused=no
    below=no
    figures=""
    for preset in dev release; do
        result=$(_dispatch "$C/tree" cut "$C/cut" $preset)
        [ "$result" != unbuilt ] || { echo "dispatch check ($preset): the VM's object did not build ($C/cut_build_$preset.log): the cut is refused"; exit 1; }
        figure=${result#* * }
        if [ "${result%% *}" = held ]; then
            line="$preset: held, $figure"
        else
            count=$(echo "$result" | cut -d' ' -f2)
            if [ ! -d "$C/base" ]; then
                mkdir -p "$C/base" && git archive HEAD | tar -x -C "$C/base" || { echo "HEAD's copy could not be made: the cut is refused"; exit 1; }
            fi
            base=$(_dispatch "$C/base" "HEAD's" "$C/base" $preset)
            base_count=$(echo "$base" | cut -d' ' -f2)
            base_figure=${base#* * }
            if [ "${base%% *}" = NOT ] && [ "${count%%:*}" -le "${base_count%%:*}" ] 2>/dev/null &&
                [ "${count##*:}" -le "${base_count##*:}" ] 2>/dev/null; then
                line="$preset: NOT HELD, $figure, no worse than HEAD's own, NOT HELD, $base_figure ($C/cut_check_$preset.log, $C/base_check_$preset.log)"
                below=yes
            else
                case "${base%% *}" in
                    held) head_said="HEAD's own held, $base_figure" ;;
                    NOT) head_said="HEAD's own NOT HELD, $base_figure, fewer than the cut's" ;;
                    *) head_said="HEAD's own VM object did not build ($C/base_build_$preset.log)" ;;
                esac
                line="$preset: NOT HELD, $figure; $head_said ($C/cut_check_$preset.log)"
                refused=yes
            fi
        fi
        echo "dispatch check, $line"
        figures="$figures- $line
"
    done
    if [ "$refused" = yes ] && [ "$READING" != reading ]; then
        echo "the dispatch check does not hold, and HEAD's own figure does not excuse it: the cut is refused"
        exit 1
    fi
    state=""
    [ "$refused" = yes ] && state=", NOT HELD at a reading cut"
    [ "$below" = yes ] && state="$state, a figure NOT HELD on HEAD as well, the cut's no worse (AQ286's rule)"
    # The figures at the note's top, under its title (a note not yet written is begun with them).
    # Each changed input named with the rule that counts it (005-11-1: two CMake files read as "by the dependency file").
    built_files=$(printf '%s\n' $vm_inputs | grep -E '^cmake/|^CMakeLists\.txt$|^CMakePresets\.json$|/CMakeLists\.txt$' | tr '\n' ' ' | sed 's/ $//')
    read_files=$(printf '%s\n' $vm_inputs | grep -vE '^cmake/|^CMakeLists\.txt$|^CMakePresets\.json$|/CMakeLists\.txt$' | tr '\n' ' ' | sed 's/ $//')
    named="${built_files:+CMake files of the build, each counted: $built_files}${built_files:+${read_files:+; }}${read_files:+the sources it reads, by $vm_source: $read_files}"
    section=$(printf '**The dispatch check** (snapshot.sh, AQ285, AQ286): the VM'"'"'s object built in a copy of %s with the cut'"'"'s files,\n%s of the files it is built from changed (%s)%s:\n\n%s' "$head" "$(echo $vm_inputs | wc -w | tr -d ' ')" "$named" "$state" "$figures")
    if [ -s snapshots/$NAME.md ]; then
        { head -n 1 snapshots/$NAME.md; printf '\n%s\n' "$section"; tail -n +2 snapshots/$NAME.md; } > snapshots/$NAME.md.tmp && mv snapshots/$NAME.md.tmp snapshots/$NAME.md
    else
        printf '# %s\n\n%s\n' "$NAME" "$section" > snapshots/$NAME.md
    fi
    # The run's tokens (plans/006-abstraction 04 R25, R28): the run's vm.cpp, preprocessed in each configuration the
    # presets build it in, token for token against HEAD's (run_tokens.py), its differences only in the declarations
    # the cut's own allowance names. A whole cut it fails is refused; the result and every hunk go into the note.
    T=$D/tokens_$NAME
    rm -rf "${T:?}" && mkdir -p "$T/head" || exit 1
    git archive HEAD | tar -x -C "$T/head" || { echo "the run tokens' copy of HEAD could not be made: the cut is refused"; exit 1; }
    tokens=$(python3 -I "$C/tree/tools/verification/run_tokens.py" compare "$T/head" "$C/tree" "$NAME" "$T/hunks.txt" 2>&1)
    tokens_held=$?
    echo "$tokens"
    if [ $tokens_held -ne 0 ] && [ "$READING" != reading ]; then
        echo "the run's tokens differ from HEAD's outside the cut's allowance ($T/hunks.txt): the cut is refused"
        exit 1
    fi
    section=$(printf '**The run tokens** (snapshot.sh, R25, R28): %s' "$(echo "$tokens" | tail -n 1 | sed 's/^run tokens: //')")
    [ ! -s "$T/hunks.txt" ] || section=$(printf '%s\n```\n%s\n```' "$section" "$(cat "$T/hunks.txt")")
    { head -n 1 snapshots/$NAME.md; printf '\n%s\n' "$section"; tail -n +2 snapshots/$NAME.md; } > snapshots/$NAME.md.tmp && mv snapshots/$NAME.md.tmp snapshots/$NAME.md
else
    echo "dispatch check: no file the VM's object is built from changed (by $vm_source)"
fi
# The exhaustive runs' record (plans/005-data 09 R20): the objects their result rests on, built from the cut's files on
# release, held by the cut's record (tools/verification/exhaustive.py check) or owed; written at the note's top. A
# reading cut is cut either way; any other is refused while owed.
X=$D/exhaustive_$NAME
rm -rf "${X:?}" && mkdir -p "$X/tree" || exit 1
git archive HEAD | tar -x -C "$X/tree" && tar -xf "$B/$NAME.tar" -C "$X/tree" || { echo "the exhaustive check's copy could not be made: the cut is refused"; exit 1; }
for path in $deleted; do rm -f "$X/tree/$path"; done
if ! (cd "$X/tree" && cmake --preset release > "$X/configure.log" 2>&1) ||
    ! bash tools/verification/gated.sh "$D/gate_$NAME.log" "$NAME's exhaustive objects (release)" dev 2 cmake --build "$X/tree/build/release" -j 4 --target pyco-script-exhaustive > "$X/build.log" 2>&1; then
    exhaustive="exhaustive: owed: its objects did not build ($X/build.log)"
else
    exhaustive=$(python3 -I "$X/tree/tools/verification/exhaustive.py" check "$X/tree/build/release")
fi
echo "$exhaustive"
if [ "${exhaustive#exhaustive: held}" = "$exhaustive" ] && [ "$READING" != reading ]; then
    echo "the exhaustive runs are owed: the cut is refused"
    exit 1
fi
section=$(printf '**The exhaustive runs** (snapshot.sh, 09 R20): %s' "${exhaustive#exhaustive: }")
if [ -s snapshots/$NAME.md ]; then
    { head -n 1 snapshots/$NAME.md; printf '\n%s\n' "$section"; tail -n +2 snapshots/$NAME.md; } > snapshots/$NAME.md.tmp && mv snapshots/$NAME.md.tmp snapshots/$NAME.md
else
    printf '# %s\n\n%s\n' "$NAME" "$section" > snapshots/$NAME.md
fi
# The kernels' rows against the handler check's table (AQ365, AQ303), on the same release copy, when the cut changes a
# library source, a kernel, the listing tool or the table (005-11-2b: AQ355 moved particles' round to other rows, and
# the table was found stale only by a stage preset's ctest): a whole cut it fails is refused, as the dispatch check's.
rows_inputs=$(printf '%s\n' $files $deleted | grep -E '^pyco-script/|^benchmarks/|^tools/kernel_listing\.cpp$|^tools/verification/handler_(table\.txt|rows\.py|check\.py)$|^tools/verification/dispatch_check\.py$' || true)
if [ -n "$rows_inputs" ]; then
    if ! bash tools/verification/gated.sh "$D/gate_$NAME.log" "$NAME's kernel listing (release)" dev 2 cmake --build "$X/tree/build/release" -j 4 --target pyco-script-kernel-listing > "$X/listing_build.log" 2>&1; then
        rows="handler rows: not run: the kernel listing did not build ($X/listing_build.log)"
    else
        rows="handler rows: $(cd "$X/tree" && python3 -I tools/verification/handler_rows.py --lldb="$(command -v lldb)" build/release/bin/pyco-script-kernel-listing benchmarks tools/verification/handler_table.txt 2>&1 | grep -v self-test | tail -1 | sed 's/^handler_rows: //')"
    fi
    echo "$rows"
    case "$rows" in
        *": held") ;;
        *) if [ "$READING" != reading ]; then echo "the kernels' rows do not hold against the handler table: the cut is refused"; exit 1; fi ;;
    esac
    section=$(printf '**The handler rows** (snapshot.sh, AQ365): %s' "${rows#handler rows: }")
    { head -n 1 snapshots/$NAME.md; printf '\n%s\n' "$section"; tail -n +2 snapshots/$NAME.md; } > snapshots/$NAME.md.tmp && mv snapshots/$NAME.md.tmp snapshots/$NAME.md
else
    echo "handler rows: no library source, kernel or table changed"
fi
[ "$READING" = reading ] || _put_in_snapshots
# AQ338: a whole cut installs its gate, the one every claimant then runs (installed_gate.py), once the gate's self-test
# passes on it; a reading cut installs nothing, its tools not yet held to a verification.
if [ -z "$READING" ]; then
    echo "the gate: $(python3 -I tools/verification/gate.py install 2>&1 | tail -1)"
fi
