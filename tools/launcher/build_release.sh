#!/bin/bash
# Builds the launcher release (Linux x86_64) into work/launcher/release and, with --archive, a .tar.xz next to it and the SDK source it was built from.
# The release has NO game data and no code derived from the game: prepare.sh makes those on the player's machine.
# Needs Docker or Podman, work/rexglue-sdk (tools/build/setup_sdk.sh) and the image eden-recomp:launcher-toolchain
# (tools/launcher/toolchain.Dockerfile). Usage: build_release.sh [--dry-run] [--archive]
set -euo pipefail
ROOT="$(cd "$(dirname "$(readlink -f "$0")")/../.." && pwd)"
WORK="${EDEN_WORK:-$ROOT/work}"; ENGINE="${ENGINE:-docker}"; IMG="${IMG:-eden-recomp:launcher-toolchain}"; JOBS="${JOBS:-6}"
DRY=0; ARCHIVE=0
for a in "$@"; do case "$a" in --dry-run) DRY=1;; --archive) ARCHIVE=1;; *) echo "ERROR: unknown option $a" >&2; exit 2;; esac; done
[ -f "$WORK/rexglue-sdk/.eden-patches-applied" ] || { echo "ERROR: $WORK/rexglue-sdk is missing or not patched. Run tools/build/setup_sdk.sh first." >&2; exit 1; }
$ENGINE image inspect "$IMG" >/dev/null 2>&1 || { echo "ERROR: the image $IMG is missing. Build it from tools/launcher/toolchain.Dockerfile." >&2; exit 1; }
L="$WORK/launcher"
[ $DRY = 0 ] || { echo "would build the SDK in $L/build and the release in $L/release (jobs: $JOBS, archive: $ARCHIVE)"; exit 0; }
mkdir -p "$L/build" "$L/release"
$ENGINE run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp -m 9g --cpus "$JOBS" -e JOBS="$JOBS" \
  -v "$WORK/rexglue-sdk:/sdk" -v "$ROOT:/repo:ro" -v "$L:/l" "$IMG" bash -euo pipefail -c '
R=/l/release; find "$R" -mindepth 1 -delete
echo "== SDK $(date +%T)"
F="--gcc-install-dir=/usr/lib/gcc/x86_64-linux-gnu/14"
cmake -S /sdk -B /l/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="$F" -DCMAKE_CXX_FLAGS="$F" -DCMAKE_INSTALL_PREFIX="$R/sdk" -DCMAKE_INSTALL_LIBDIR=lib \
  -DVulkan_INCLUDE_DIR=/usr/local/include -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_ENABLE_PERF_COUNTERS=ON > /l/cmake.log 2>&1 || { tail -30 /l/cmake.log; exit 11; }
cmake --build /l/build -j "$JOBS" > /l/build.log 2>&1 || { grep -E "error|FAILED" /l/build.log | head -20; exit 12; }
cmake --install /l/build > /l/install.log 2>&1 || { tail /l/install.log; exit 13; }
echo "== helper $(date +%T)"
mkdir -p "$R/tools"
clang++ $F -std=c++20 -O2 -static-libstdc++ -static-libgcc -fuse-ld=lld -s -o "$R/tools/eden-prep" /repo/tools/launcher/eden_prep.cpp
find "$R/sdk/lib" -maxdepth 1 -name "*.so*" -type f -exec "$R/tools/eden-prep" sort-eh-frame {} +
echo "== sysroot $(date +%T)"
S="$R/sysroot"; mkdir -p "$S/usr/lib64" "$R/licenses"
P="libc6-dev linux-libc-dev libstdc++-14-dev libgcc-14-dev libc6 libgcc-s1 libstdc++6"
dpkg -L $P | sed "s#^/lib#/usr/lib#" | grep -E "^/usr/(include|lib|lib64)/" | grep -vE "/(gconv|audit|locale)/|/lib(a|hwa|l|t|ub)san|/ld-linux" | sort -u \
  | while read -r f; do if [ -f "$f" ] || [ -L "$f" ]; then mkdir -p "$S$(dirname "$f")"; cp -a "$f" "$S$f"; fi; done
ln -s usr/lib "$S/lib"; ln -s usr/lib64 "$S/lib64"
cp -L /lib64/ld-linux-x86-64.so.2 "$S/usr/lib64/"
echo "== assemble $(date +%T)"
cp -a /opt/toolchain "$R/toolchain"; mv "$R/toolchain/licenses/"* "$R/licenses/"; rmdir "$R/toolchain/licenses"
/repo/tools/launcher/collect_licenses.sh /sdk "$R/licenses"; cp /repo/LICENSE "$R/LICENSE"
mkdir "$R/game"; cp -r /repo/game/src /repo/game/eden_manifest.toml "$R/game/"
cp /repo/tools/launcher/{prepare.sh,start.sh,recomplauncher.json} /repo/tools/package/play.sh "$R/"
chmod 755 "$R"/*.sh
( cd "$R"; find . -type f ! -name BUILD_ID -print0 | sort -z | xargs -0 sha256sum | sha256sum | cut -c1-16 > BUILD_ID )
echo "== done $(date +%T): $(cat "$R/BUILD_ID")"; du -sh "$R" "$R"/*
'
"$ROOT/tools/launcher/check_release.sh" "$L/release" ${EDEN_GAME:+"$EDEN_GAME"}
if [ $ARCHIVE = 1 ]; then
  out="$L/child-of-eden-recomp-linux-x86_64.tar.xz"
  tar -C "$L" --transform 's#^release#child-of-eden-recomp#' --owner=0 --group=0 -cf - release | xz -T"$JOBS" -6 > "$out.partial" && mv "$out.partial" "$out"
  # The matching source of the SDK binaries (GPL/LGPL parts), without git data, build output and the unused prebuilt binutils.
  src="$L/child-of-eden-recomp-sdk-source.tar.xz"
  tar -C "$WORK" --owner=0 --group=0 --exclude=.git --exclude=rexglue-sdk/out --exclude=rexglue-sdk/tools/binutils -cf - rexglue-sdk \
    | xz -T"$JOBS" -6 > "$src.partial" && mv "$src.partial" "$src"
  ls -la "$out" "$src"
fi
