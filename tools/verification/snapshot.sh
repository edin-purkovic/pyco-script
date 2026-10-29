#!/bin/bash
# tools/verification/snapshot.sh: a snapshot, cut against the HEAD given: every file changed against it and every new
# one, plans/, CLAUDE.md and .gitignore excluded (the auditor's), as snapshots/<name>.tar, its manifest
# snapshots/<name>.sha256 and the diff snapshots/<name>.diff; the files deleted against HEAD (none expected) named, their
# removal in the diff, since a tar holds no deletion; the tar unpacked into a fresh directory and checked against the
# manifest; and the sources hash, each file of the hashed set in LC_ALL=C order, as the notes give it.
# Usage: bash tools/verification/snapshot.sh <name, e.g. 004-00> <the HEAD it is cut against> <scratch directory>
# The scratch directory holds the hash lists and the unpacked copy.
set -u
export LC_ALL=C
NAME=$1
HEAD_GIVEN=$2
mkdir -p "$3" || exit 1
D=$(cd "$3" && pwd)
cd "$(dirname "$0")/../.." || exit 1
REPO=$PWD
head=$(git rev-parse HEAD)
[ "$head" = "$(git rev-parse "$HEAD_GIVEN")" ] || { echo "HEAD is $head, not $HEAD_GIVEN"; exit 1; }
[ -z "$(git diff --cached --name-only)" ] || { echo "something is staged"; exit 1; }
changed=$(git diff --name-only --diff-filter=d HEAD -- . ':(exclude)plans' ':(exclude)CLAUDE.md' ':(exclude).gitignore' | sort)
deleted=$(git diff --name-only --diff-filter=D HEAD -- . ':(exclude)plans' ':(exclude)CLAUDE.md' ':(exclude).gitignore' | sort)
added=$(git ls-files --others --exclude-standard -- . ':(exclude)plans' ':(exclude)CLAUDE.md' ':(exclude).gitignore' | sort)
files=$(printf '%s\n' $changed $added | sort)
echo "$(echo "$changed" | grep -c .) changed, $(echo "$added" | grep -c .) new, $(echo "$deleted" | grep -c .) deleted"
echo "deleted: $(echo $deleted)"
shasum -a 256 $files > $D/tree_$NAME.sha
find pyco-script tests cmake benchmarks docs/language CMakeLists.txt CMakePresets.json -type f ! -name .DS_Store | sort | xargs shasum -a 256 > $D/sources_$NAME.sha
echo "sources: $(wc -l < $D/sources_$NAME.sha | tr -d ' ') files, together $(shasum -a 256 $D/sources_$NAME.sha | cut -d' ' -f1)"
rm -f snapshots/$NAME.tar
COPYFILE_DISABLE=1 tar -cf snapshots/$NAME.tar $files
cat $D/tree_$NAME.sha > snapshots/$NAME.sha256
{
    echo "# Diff of snapshot $NAME against HEAD $head"
    git diff HEAD -- $changed $deleted
    for path in $added; do git diff --no-index /dev/null "$path"; done
} > snapshots/$NAME.diff
rm -rf $D/unpack_$NAME && mkdir $D/unpack_$NAME && tar -xf snapshots/$NAME.tar -C $D/unpack_$NAME
checked=$(cd $D/unpack_$NAME && shasum -a 256 -c $REPO/snapshots/$NAME.sha256 | grep -c ': OK$')
echo "unpacked and checked: $checked of $(wc -l < snapshots/$NAME.sha256 | tr -d ' ')"
echo "tar: $(shasum -a 256 snapshots/$NAME.tar | cut -d' ' -f1), $(tar -tf snapshots/$NAME.tar | wc -l | tr -d ' ') files"
echo "manifest: $(shasum -a 256 snapshots/$NAME.sha256 | cut -d' ' -f1)"
echo "diff: $(wc -l < snapshots/$NAME.diff | tr -d ' ') lines, $(shasum -a 256 snapshots/$NAME.diff | cut -d' ' -f1)"
echo "head: $head"
