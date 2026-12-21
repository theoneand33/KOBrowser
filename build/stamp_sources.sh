#!/usr/bin/env bash
# Gives a patched Chromium checkout timestamps that depend only on content, so
# a build directory saved by an earlier CI job can be restored and built on:
#   build/stamp_sources.sh <chromium src>
#
# siso re-hashes only the sources whose timestamp changed. Every file gets one
# fixed date, except the files this project changed or added (git status of
# src), which get that date plus an offset taken from their content hash. A
# patch that changes a file therefore changes its timestamp, and siso rebuilds
# what depends on it; an unchanged checkout gets the same timestamps in every
# job. Upstream files only match across jobs for the same CHROMIUM_REF, so a
# saved build directory is reused only for that release (build-part.yml).
set -euo pipefail
SRC=${1:?usage: stamp_sources.sh <chromium src>}
BASE=946684800  # 2000-01-01

# List the changed files before touching anything: once every timestamp has
# changed, git status would re-hash the whole checkout.
changed=$(mktemp)
trap 'rm -f "$changed"' EXIT
git -C "$SRC" status --porcelain=v1 -z --untracked-files=all | tr '\0' '\n' | cut -c4- > "$changed"

find "$SRC" -path "$SRC/out" -prune -o -print0 | xargs -0 touch -h -d "@$BASE"

n=0
while IFS= read -r f; do
    case $f in out/*) continue ;; esac
    p=$SRC/$f
    [ -f "$p" ] && [ ! -L "$p" ] || continue
    h=$(sha256sum "$p" | cut -c1-7)
    touch -d "@$((BASE + 16#$h))" "$p"
    n=$((n + 1))
done < "$changed"
echo "stamp_sources: fixed timestamps in $SRC, $n changed files stamped by content"
