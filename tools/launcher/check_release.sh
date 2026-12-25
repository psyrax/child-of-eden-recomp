#!/bin/bash
# Fails if a release folder holds anything from the game: disc files, executables of the console, translated code or the
# compiled game. Usage: check_release.sh <release folder> [<extracted disc folder, to compare every file by hash>]
set -uo pipefail
R="${1:?usage: check_release.sh <release folder> [<extracted disc>]}"; G="${2:-}"
[ -f "$R/BUILD_ID" ] || { echo "ERROR: $R is not a release folder (no BUILD_ID)" >&2; exit 2; }
bad=0; hit() { [ -z "$2" ] || { echo "FOUND ($1):"; echo "$2" | head -10; bad=1; }; }
hit "names of game or generated files" "$(find "$R" \( -iname '*.xex' -o -iname '*.iso' -o -iname 'eden_recomp*' -o -iname 'eden_funcs*' -o -iname 'eden_init*' -o -iname 'eden_register*' -o -name eden -o -name generated -o -name recompdata -o -iname '*.xsh' -o -iname '*.xpso' \))"
hit "console executable (XEX2)" "$(find "$R" -type f -size +3c -exec sh -c 'for f; do [ "$(head -c4 "$f" | tr -d "\0")" = XEX2 ] && echo "$f"; done' _ {} +)"
hit "translated functions in a binary" "$(find "$R" -type f \( -name '*.so*' -o -name '*.a' -o -name '*.o' -o -path '*/bin/*' \) -exec grep -laE '(__imp__)?sub_8[23][0-9A-F]{6}' {} +)"
n=0
if [ -n "$G" ]; then
  [ -f "$G/default.xex" ] || { echo "ERROR: $G has no default.xex; cannot compare" >&2; exit 2; }
  t=$(mktemp -d); trap 'rm -rf "${t:?}"' EXIT
  # Same size first, then hash: enough, and it avoids reading the whole disc.
  find "$R" -type f -size +0 -printf '%s\n' | sort -u > "$t/sizes"
  find -L "$G" -type f -size +0 -printf '%s %p\n' | awk 'NR==FNR{s[$1];next} $1 in s{sub(/^[0-9]+ /,"");print}' "$t/sizes" - | tr '\n' '\0' | xargs -0 -r sha256sum | cut -c1-64 | sort -u > "$t/game"
  find "$R" -type f -size +0 -print0 | xargs -0 sha256sum > "$t/rel"
  hit "identical to a file of the disc" "$(awk 'NR==FNR{g[$1];next} $1 in g' "$t/game" "$t/rel")"
  n=$(find -L "$G" -type f | wc -l)
fi
echo "checked $(find "$R" -type f | wc -l) files against $n disc files"
[ $bad = 0 ] && echo "OK: nothing from the game" || { echo "ERROR: do not publish this release" >&2; exit 1; }
