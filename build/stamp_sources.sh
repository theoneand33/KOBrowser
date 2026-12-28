#!/usr/bin/env bash
# Gives a patched Chromium checkout timestamps that survive a fresh checkout, so
# a build directory saved by an earlier CI job can be restored and built on:
#   build/stamp_sources.sh <chromium src> <build dir>
#
# siso rebuilds an output only when one of its sources is newer than it. Every
# upstream file gets one old fixed date. The files this project changed or added
# (git status of src) get the current time when their content differs from what
# the build directory was last stamped with, and keep their earlier timestamp
# otherwise. <build dir>/source_stamps records content hash, timestamp and path,
# and travels with the saved build directory. Upstream files only match across
# jobs for the same CHROMIUM_REF, so a saved build directory is reused only for
# that release (build-part.yml).
set -euo pipefail
SRC=${1:?usage: stamp_sources.sh <chromium src> <build dir>}
STAMPS=${2:?usage: stamp_sources.sh <chromium src> <build dir>}/source_stamps
BASE=946684800  # 2000-01-01
NOW=$(date +%s)

declare -A old_hash old_time
if [ -f "$STAMPS" ]; then
    while read -r h t f; do
        old_hash[$f]=$h
        old_time[$f]=$t
    done < "$STAMPS"
fi

# List the changed files before touching anything: once every timestamp has
# changed, git status would re-hash the whole checkout. Files stamped earlier
# stay listed: one that is back to its upstream content has changed too.
files=$(mktemp)
trap 'rm -f "$files" "$STAMPS.tmp"' EXIT
{
    git -C "$SRC" status --porcelain=v1 -z --untracked-files=all | tr '\0' '\n' | cut -c4-
    [ ! -f "$STAMPS" ] || cut -d' ' -f3- "$STAMPS"
} | sort -u > "$files"

find "$SRC" -path "$SRC/out" -prune -o -print0 | xargs -0 touch -h -d "@$BASE"

n=0
changed=0
: > "$STAMPS.tmp"
while IFS= read -r f; do
    case $f in out/*) continue ;; esac
    p=$SRC/$f
    [ -f "$p" ] && [ ! -L "$p" ] || continue
    h=$(sha256sum "$p" | cut -d' ' -f1)
    t=$NOW
    if [ "${old_hash[$f]:-}" = "$h" ]; then
        t=${old_time[$f]}
    else
        changed=$((changed + 1))
        echo "stamp_sources: rebuilding for $f"
    fi
    touch -d "@$t" "$p"
    echo "$h $t $f" >> "$STAMPS.tmp"
    n=$((n + 1))
done < "$files"
mv "$STAMPS.tmp" "$STAMPS"
echo "stamp_sources: $n project files in $SRC, $changed changed since the saved build"
