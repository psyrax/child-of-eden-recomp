#!/bin/bash
# Starts the game that prepare.sh built. Options: see play.sh.
R="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
DATA="${RECOMPLAUNCHER_DATA:-$R/recompdata}"
[ -f "$DATA/ready" ] || { echo "The game has not been set up yet. Run $R/prepare.sh --game=<your disc image>."; exit 2; }
exec "$DATA/play.sh" "$@"
