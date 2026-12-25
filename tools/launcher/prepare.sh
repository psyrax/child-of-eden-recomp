#!/bin/bash
# Setup step of the launcher release: builds the game on the player's machine from their own disc image. No root, no
# container, no system compiler; writes only under the data folder. It can be interrupted at any point and run again.
#   prepare.sh [--game=<disc image, or folder with default.xex>] [--data=<folder>] [--jobs=N] [--dry-run]
# --game may be left out once the disc has been extracted (keeps_copy). Protocol: "progress <0-1> <text>" lines,
# "wrong-input game <reason>" for a bad disc, the reason of a failure on the last line.
set -uo pipefail
R="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
DATA="${RECOMPLAUNCHER_DATA:-$R/recompdata}"; GAME=""; JOBS=""; DRY=0
for a in "$@"; do case "$a" in
  --game=*) GAME="${a#*=}";; --data=*) DATA="${a#*=}";; --jobs=*) JOBS="${a#*=}";; --dry-run) DRY=1;;
  *) echo "Unknown option: $a"; exit 2;;
esac; done
XEX_SHA=58d0eec0219d110dfdc55a9a6e071995631457654f403df312afad43daa788ed   # default.xex, "USA, Europe" disc
NEED_GLIBC=2.39
fail() { echo "$*"; exit 1; }
wrong() { echo "wrong-input game $*"; exit 1; }
say() { echo "progress $1 $2"; }
sha() { sha256sum "$1" 2>/dev/null | cut -d' ' -f1; }

[ -n "$DATA" ] || fail "The data folder is empty: pass --data=<folder>."
DATA="$(readlink -m "$DATA")"; [ "$DATA" != / ] || fail "The data folder cannot be /."
[ -z "$GAME" ] || GAME="$(readlink -m "$GAME")"
[ "$(uname -m)" = x86_64 ] || fail "This build only runs on 64-bit PCs (x86_64)."
have=$(getconf GNU_LIBC_VERSION 2>/dev/null | cut -d' ' -f2)
[ -n "$have" ] && [ "$(printf '%s\n%s\n' $NEED_GLIBC "$have" | sort -V | head -1)" = $NEED_GLIBC ] \
  || fail "Your system is too old: it needs glibc $NEED_GLIBC or newer and has ${have:-none}."
VERSION=$(cat "$R/BUILD_ID" 2>/dev/null) || fail "The download is incomplete (BUILD_ID is missing). Reinstall the game."

missing=$(LD_LIBRARY_PATH="$R/sdk/lib" ldd "$R"/sdk/lib/*.so 2>/dev/null | awk '/not found/{print $1}' | sort -u | tr '\n' ' ')
[ -z "$missing" ] || fail "Your system is missing libraries that the game needs: ${missing% }. Install them with your package manager and press Set Up again."

# This script replaces bin/, build/ and assets/ in the data folder: never touch folders that it did not make.
MARK="$DATA/.child-of-eden-recomp"
if [ ! -f "$MARK" ]; then
  for d in bin bin.new build assets assets.partial; do
    [ ! -e "$DATA/$d" ] || fail "$DATA already has a '$d' folder that does not belong to this game. Choose another data folder."
  done
fi

READY="$DATA/ready"
if [ "$(cat "$READY" 2>/dev/null)" = "$VERSION" ] && [ -x "$DATA/bin/eden" ] && [ "$(sha "$DATA/assets/default.xex")" = $XEX_SHA ]; then
  say 1 "Already built"; exit 0
fi

# --- What is needed, before touching anything
extracted=0; [ "$(cat "$DATA/.extracted" 2>/dev/null)" = $XEX_SHA ] && [ "$(sha "$DATA/assets/default.xex")" = $XEX_SHA ] && extracted=1
if [ $extracted = 0 ]; then
  [ -n "$GAME" ] || fail "Choose your Child of Eden disc image (.iso) first."
  say 0.01 "Checking your disc"
  if [ -d "$GAME" ]; then
    [ -f "$GAME/default.xex" ] || wrong "There is no default.xex in that folder. Choose the folder with the disc's files."
    got=$(sha "$GAME/default.xex")
  else
    [ -r "$GAME" ] || wrong "That file cannot be read."
    err=$("$R/tools/eden-prep" cat "$GAME" default.xex 2>&1 >/dev/null) || wrong "Not a usable disc image: $err."
    got=$("$R/tools/eden-prep" cat "$GAME" default.xex | sha256sum | cut -d' ' -f1)
  fi
  [ "$got" = $XEX_SHA ] || wrong "This is another game or another version. Only the USA, Europe disc of Child of Eden works."
fi
if [ $DRY = 0 ]; then mkdir -p "$DATA" || fail "Cannot write to $DATA."; fi
near="$DATA"; while [ ! -d "$near" ]; do near="$(dirname "$near")"; done
need=4000; [ $extracted = 0 ] || need=1500   # MB: 2.3 GB of game data + the build tree
free=$(df -Pm "$near" | awk 'NR==2{print $4}')
[ "${free:-0}" -ge $need ] || fail "Not enough disk space: $need MB are needed and $free MB are free. Free some space and press Set Up again."
mem=$(awk '/^MemAvailable/{print int($2/1024)}' /proc/meminfo); cpus=$(nproc)
if [ -z "$JOBS" ]; then
  JOBS=$(( (mem - 1000) / 1000 )); [ $JOBS -le "$cpus" ] || JOBS=$cpus; [ $JOBS -ge 1 ] || JOBS=1
fi
[ $DRY = 0 ] || { echo "would build in $DATA with $JOBS jobs (free: $free MB, memory: $mem MB, extracted: $extracted)"; exit 0; }

exec 9> "$DATA/.lock"; flock -n 9 || fail "Another setup of this game is still running. Wait for it to finish."
mkdir -p "$DATA/logs" && touch "$MARK" || fail "Cannot write to $DATA."
LOG="$DATA/logs/prepare.log"
echo "== $(date) release $VERSION, jobs $JOBS, memory $mem MB, free $free MB" >> "$LOG"
rm -f "$READY"

# --- 1. Game data
if [ $extracted = 0 ]; then
  rm -rf "${DATA:?}/assets.partial" "${DATA:?}/assets"; rm -f "$DATA/.extracted"
  if [ -d "$GAME" ]; then
    say 0.03 "Copying the game's files"
    cp -r --reflink=auto "$GAME" "$DATA/assets.partial" 2>> "$LOG" || fail "Could not copy the game's files. See $LOG."
  else
    "$R/tools/eden-prep" extract "$GAME" "$DATA/assets.partial" 2>> "$LOG" \
      | while read -r _ f; do f=$((10#${f/./})); printf 'progress 0.%03d Unpacking your disc\n' $((20 + f * 130 / 100)); done || fail "Unpacking failed: $(tail -1 "$LOG")"
  fi
  [ "$(sha "$DATA/assets.partial/default.xex")" = $XEX_SHA ] || fail "The unpacked files are damaged. Press Set Up again."
  mv "$DATA/assets.partial" "$DATA/assets" && sync -f "$DATA" && echo $XEX_SHA > "$DATA/.extracted" || fail "Cannot write to $DATA."
fi

# --- 2. Translation (PowerPC -> C++). Only relative paths from here on, so any install path works.
B="${DATA:?}/build"
if [ "$(cat "$B/.release" 2>/dev/null)" != "$VERSION" ]; then
  rm -rf "${DATA:?}/build"; mkdir "$B" && echo "$VERSION" > "$B/.release" || fail "Cannot write to $B."
fi
cd "$B" || fail "Cannot write to $B."
for l in sdk toolchain sysroot tools; do ln -sfn "$R/$l" $l; done; ln -sfn ../assets game
if [ ! -f .codegen-done ]; then
  say 0.16 "Translating the game's code"
  rm -rf ./project; mkdir project && cp -r "$R/game/." project/ || fail "Could not prepare the build folder. Is the disk full?"
  # Without REX_LOG_FILE_NAME the tool logs next to itself, or in the player's ~/.config if the release is read-only.
  ( cd project && REX_LOG_FILE_NAME="$DATA/logs/codegen.log" LD_LIBRARY_PATH="$R/sdk/lib" ../sdk/bin/rexglue codegen eden_manifest.toml ) >> "$LOG" 2>&1 \
    || fail "Translating the game's code failed. See $LOG."
  [ -f project/generated/default/sources.cmake ] || fail "Translating the game's code left no output. See $LOG."
  sync -f . && touch .codegen-done
fi

# --- 3. Compile and link
{
  cat <<'N'
ninja_required_version = 1.10
builddir = .
base = --target=x86_64-linux-gnu --sysroot=sysroot --gcc-install-dir=sysroot/usr/lib/gcc/x86_64-linux-gnu/14
flags = $base -O3 -DNDEBUG -std=gnu++23 -mcmodel=large -msse4.1 -DIMGUI_USER_CONFIG=\"rex/ui/imgui_config.h\" -DREX_PHYSICAL_OFFSET_IN_CODE=0 -Iproject -Iproject/src -Iproject/generated/default -Isdk/include -Isdk/include/simde
gen = -fasynchronous-unwind-tables -g0
rule cxx
  command = toolchain/bin/clang++ $flags $extra -MD -MF $out.d -c $in -o $out
  description = $out
  depfile = $out.d
  deps = gcc
rule link
  command = toolchain/bin/clang++ $base -O3 --ld-path=toolchain/bin/ld.lld -Wl,--no-relax @$out.rsp -o $out '-Wl,-rpath,$$ORIGIN' $libs && tools/eden-prep sort-eh-frame $out
  description = link $out
  rspfile = $out.rsp
  rspfile_content = $in
build obj/pch.pch: cxx project/generated/default/eden_pch.h
  extra = $gen -x c++-header -fpch-instantiate-templates
N
  objs=""
  for f in project/generated/default/*.cpp; do
    o="obj/gen/$(basename "$f").o"; objs+=" $o"
    printf 'build %s: cxx %s | obj/pch.pch\n  extra = $gen -include-pch obj/pch.pch\n' "$o" "$f"
  done
  for f in project/src/*.cpp sdk/lib/cmake/rexglue/rexglue_host_alloc_stub.cpp; do
    o="obj/host/$(basename "$f").o"; objs+=" $o"
    printf 'build %s: cxx %s\n  extra = -DREXGLUE_BUILD_CONFIG=\\"Release\\"\n' "$o" "$f"
  done
  printf 'build eden: link%s\n  libs = sdk/lib/librexxenos.a sdk/lib/librexxam.so sdk/lib/librexxbdm.so sdk/lib/librexapp.so sdk/lib/librexkernel.so sdk/lib/librexppc.so sdk/lib/librexbase.so -Wl,-rpath-link,sdk/lib\ndefault eden\n' "$objs"
} > build.ninja.new || fail "Cannot write to $B. Is the disk full?"
mv build.ninja.new build.ninja
say 0.25 "Compiling the game (this takes a while)"
# "stage.log" holds only this run, so an old error is never reported again.
NINJA_STATUS='@%f/%t@ ' toolchain/bin/ninja -j "$JOBS" 2>&1 | tee stage.log \
  | while IFS='@/ ' read -r e n t _; do   # not awk: mawk holds its input back and the bar would freeze
      [[ -z "$e" && "$n" =~ ^[0-9]+$ && "$t" =~ ^[0-9]+$ ]] || continue
      printf 'progress 0.%03d Compiling the game (%d of %d)\n' $((250 + 720 * n / t)) "$n" "$t"
    done
rc=${PIPESTATUS[0]}; cat stage.log >> "$LOG"
if [ "$rc" != 0 ]; then
  grep -E 'error:|Killed|No space left' stage.log | tail -3
  fail "Compiling failed. Press Set Up again to continue from where it stopped; if it fails again, send $LOG."
fi

# --- 4. Put the playable game together; "ready" is written last
say 0.98 "Finishing"
rm -rf "${DATA:?}/bin.new"
mkdir "$DATA/bin.new" && cp eden "$DATA/bin.new/" && cp -L "$R"/sdk/lib/*.so* "$DATA/bin.new/" \
  && install -m 755 "$R/play.sh" "$DATA/play.sh" || fail "Could not copy the finished game. Is the disk full?"
if [ -f "$DATA/bin/eden.toml" ]; then cp "$DATA/bin/eden.toml" "$DATA/bin.new/" || fail "Could not keep your settings."; fi
rm -rf "${DATA:?}/bin"
mv "$DATA/bin.new" "$DATA/bin" && sync -f "$DATA" && echo "$VERSION" > "$READY" || fail "Could not finish. Is the disk full?"
cd "$DATA" && rm -rf "${DATA:?}/build"
echo "== $(date) done" >> "$LOG"
say 1 "Ready to play"
