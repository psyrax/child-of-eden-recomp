#!/bin/bash
# Copy the files changed in the Mac SDK clone (vs. the baseline commit) to C:\eden-xbox\rexglue-sdk on the Windows PC.
# Deleted files are listed in .deleted and removed remotely.
set -euo pipefail
# EDEN_XBOX_SDK: the Mac (or Linux) working clone of the SDK, on the `uwp` branch.
# EDEN_XBOX_HOST: user@host of the Windows build machine (OpenSSH server, C:\eden-xbox).
# EDEN_XBOX_SSH_OPTS: optional extra ssh/scp options, e.g. "-o UserKnownHostsFile=~/.ssh/known_hosts_win".
: "${EDEN_XBOX_SDK:?set EDEN_XBOX_SDK to the SDK working clone (branch uwp)}"
: "${EDEN_XBOX_HOST:?set EDEN_XBOX_HOST to user@host of the Windows build machine}"
SDK="$(cd "$EDEN_XBOX_SDK" && pwd)"
HOST="$EDEN_XBOX_HOST"
read -r -a SSH <<< "${EDEN_XBOX_SSH_OPTS:-}"
BASE=$(git -C "$SDK" rev-list --max-parents=0 HEAD >/dev/null; git -C "$SDK" log --format=%H --grep='^Baseline: eden patch series' -1)
[ -n "$BASE" ] || { echo "baseline commit not found in $SDK"; exit 1; }
TMP=$(mktemp -d "${TMPDIR:-/tmp}/sync.XXXX")
cd "$SDK"
{ git diff --name-only --diff-filter=d "$BASE"; git ls-files --others --exclude-standard; } | sort -u > "$TMP/files"
git diff --name-only --diff-filter=D "$BASE" > "$TMP/deleted" || true
[ -s "$TMP/files" ] || { echo "nothing to sync"; exit 0; }
COPYFILE_DISABLE=1 tar cf "$TMP/sync.tar" -T "$TMP/files"
scp -q ${SSH[@]+"${SSH[@]}"} "$TMP/sync.tar" "$HOST:C:/eden-xbox/sync.tar"
ssh ${SSH[@]+"${SSH[@]}"} "$HOST" "cd C:\\eden-xbox\\rexglue-sdk; git checkout -q -- .; tar xf C:\\eden-xbox\\sync.tar; git status --short | Measure-Object | Select -Expand Count"
echo "synced $(wc -l < "$TMP/files") files"
rm -rf "$TMP"
