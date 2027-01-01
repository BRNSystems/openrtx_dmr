#!/bin/bash
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Make a copy of a branch whose history may be published: see
# MDUV380_LICENSING.md, "Blocks making the repository public".
#   scripts/public_history.sh <new directory> [branch]
# This repository stays as it is, and nothing is pushed. Needs uvx (uv), which
# gets git-filter-repo.
set -e
[ -n "$1" ] || { echo "usage: public_history.sh <new directory> [branch]"; exit 2; }
[ ! -e "$1" ] || { echo "Error: $1 exists"; exit 2; }
SRC=$(cd "$(git rev-parse --git-common-dir)" && pwd)
BRANCH=${2:-mduv3x0p}
REMOVED="platform/drivers/audio/ambe_tyt.c platform/drivers/audio/ambe_tyt_tables.h
scripts/merge_ambe_codec.py .bisect_run.sh"
# dmr_UV3x0.cpp under the OpenGD77 licence, and its first GPL version
RESTRICTED="365752e3 f8754d91 0cda0b47 e2ecbed9 f22b02cc"
GPL=f7886cbd

git clone -q --no-local --no-tags --single-branch --branch "$BRANCH" "$SRC" "$1"
cd "$1"
git remote remove origin
export GPL_FILE="$PWD/.git/dmr_gpl.cpp"
export RESTRICTED
git cat-file blob $GPL > "$GPL_FILE"
args=()
for f in $REMOVED; do args+=(--path "$f"); done
uvx -q git-filter-repo --force --invert-paths "${args[@]}" \
  --blob-callback '
import os
if blob.original_id[:8].decode() in os.environ["RESTRICTED"].split():
    with open(os.environ["GPL_FILE"], "rb") as f:
        blob.data = f.read()
blob.data = re.sub(rb"/home/brun[o]/", b"/home/user/", blob.data)
' --message-callback '
return re.sub(rb"\n*[^\n]*https://claude\.ai/code/session_\w+[^\n]*", b"", message)
' > .git/filter.log 2>&1 || { tail -5 .git/filter.log; exit 1; }
rm "$GPL_FILE"

# What must not be there any more
bad=0
for f in $REMOVED; do
  [ -z "$(git log --all --format=%h -- "$f")" ] || { echo "FAIL $f"; bad=1; }
done
for b in $RESTRICTED; do
  ! git cat-file -e "$b" 2>/dev/null || { echo "FAIL blob $b"; bad=1; }
done
n=$(git log --all --format=%h -G'Licensed under the OpenGD77' -- '*.c' '*.cpp' '*.h' '*.py' | wc -l)
[ "$n" = 0 ] || { echo "FAIL OpenGD77 licence in $n commits"; bad=1; }
n=$(git log --all --format=%B | grep -c 'claude.ai/code/session' || true)
[ "$n" = 0 ] || { echo "FAIL $n session links"; bad=1; }
if [ "$(git rev-parse "HEAD^{tree}")" = "$(git --git-dir="$SRC" rev-parse "$BRANCH^{tree}")" ]; then
  echo "The files are those of $BRANCH"
else
  echo "Files that differ from $BRANCH:"
  git --git-dir="$SRC" ls-tree -r "$BRANCH" > .git/before
  git ls-tree -r HEAD | diff .git/before - | grep '^[<>]' || true
fi
[ $bad = 0 ] && echo "OK $(git rev-list --count HEAD) commits in $PWD"
exit $bad
