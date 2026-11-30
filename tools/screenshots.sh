#!/usr/bin/env bash
# Makes the screenshots of the README (docs/screenshots/*.png) from your own
# ROM sets with the host harness:
#
#   hosttest/build.sh
#   tools/screenshots.sh <romroot>   # the folder with GALAGA88, PACMANIA, SPLATTER, DSPIRIT, SHADOWLD and DANGSEED
#
# For each game the title of the attract mode, then two pictures of the game
# played with scripted input (a coin, start, then mostly right, button 1
# often and button 2 now and then). The picture alone, in the harness's
# default view, doubled: Splatterhouse's and Shadowland's 288x224, the
# vertical games upright (224x288), as the board shows them with Tate off.
# The frames were chosen with the first version of each set; another version
# may show something else at the same frame.
#
# From pico-toaplan's tools/screenshots.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
ROMROOT=${1:?usage: tools/screenshots.sh <romroot>}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
mkdir -p docs/screenshots
PLAY="--coin 1000 --start 1100 --play 1200"
run() { # <game> <dir> <frames> <every> [options]: the frames every <every> into $OUT/<dir>
  local g=$1 d=$2 n=$3 e=$4
  shift 4
  mkdir -p "$OUT/$d"
  ./hosttest/ns1_host "$ROMROOT" "$g" "$n" "$e" "$OUT/$d" "$@" > /dev/null 2>&1
}
run galaga88 g88 2601 100 $PLAY
run pacmania pm 2901 100 $PLAY
run pacmania pmt 3301 3300 # its title comes after the first demo: the attract mode without a coin
run splatter spl 2701 100 $PLAY
run dspirit ds 3301 100 $PLAY
run shadowld sl 2201 100 $PLAY
run shadowld slt 241 240 # its title at frame 240
run dangseed dse 3201 100 $PLAY
run dangseed dset 1141 1140 # its title after frame 1000: the attract mode without a coin
shot() { # <dir> <frame> <name>
  local f
  f=$(printf '%s/%s/frame_%05d' "$OUT" "$1" "$2")
  python3 hosttest/ppm2png.py --x2 "$f.ppm" > /dev/null
  mv "$f.png" "docs/screenshots/$3.png"
}
shot g88 600 galaga88-title
shot g88 2000 galaga88-play1
shot g88 2600 galaga88-play2
shot pmt 3300 pacmania-title
shot pm 2200 pacmania-play1
shot pm 2900 pacmania-play2
shot spl 300 splatter-title
shot spl 1800 splatter-play1
shot spl 2700 splatter-play2
shot ds 300 dspirit-title
shot ds 2400 dspirit-play1
shot ds 3300 dspirit-play2
shot slt 240 shadowld-title
shot sl 1600 shadowld-play1
shot sl 2200 shadowld-play2
shot dset 1140 dangseed-title
shot dse 2400 dangseed-play1
shot dse 3200 dangseed-play2
ls -l docs/screenshots
