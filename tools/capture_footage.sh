#!/usr/bin/env bash
# Takes the pictures tools/mkartwork.py lays out from your own ROM sets (the
# sets are not part of this project, so neither are pictures of the games):
#
#   tools/capture_footage.sh <romroot> <outdir>
#
# <romroot> holds the folders GALAGA88, PACMANIA, SPLATTER, DSPIRIT, SHADOWLD
# and DANGSEED as on the SD card. The host harness plays the attract mode,
# then each game with the input of tools/screenshots.sh; each picture is the
# game's picture alone, as PPM, in the harness's default view: Splatterhouse's
# and Shadowland's 288x224, the vertical games upright (224x288). For every
# game there are two: title-<game>.ppm, its title screen, and play-<game>.ppm,
# a moment of play. The frames are those of tools/screenshots.sh, chosen with
# the first version of each set; another version may show something else at
# the same frame. To change a part of the artwork, copy another frame over
# its name.
#
# From pico-toaplan's tools/capture_footage.sh.
set -euo pipefail
cd "$(dirname "$0")/.."

[ $# -eq 2 ] || { sed -n 2,17p "$0"; exit 1; }
roms=$1
out=$2
work="$out/frames"

[ -x hosttest/ns1_host ] || hosttest/build.sh

# run <dir> <game> <frames> <every> [harness options]
run() {
    local dir=$1 game=$2 frames=$3 every=$4
    shift 4
    mkdir -p "$work/$dir"
    ./hosttest/ns1_host "$roms" "$game" "$frames" "$every" "$work/$dir" "$@" > /dev/null 2>&1
}
play=(--coin 1000 --start 1100 --play 1200)
run galaga88 galaga88 2001 100 "${play[@]}"
run pacmania pacmania 2201 100 "${play[@]}"
run pacmania-title pacmania 3301 3300 # its title comes after the first demo
run splatter splatter 1801 100 "${play[@]}"
run dspirit dspirit 2401 100 "${play[@]}"
run shadowld shadowld 1601 100 "${play[@]}"
run shadowld-title shadowld 241 240
run dangseed dangseed 2401 100 "${play[@]}"
run dangseed-title dangseed 1141 1140 # its title after frame 1000

grab() { cp "$work/$1/frame_$(printf %05d "$2").ppm" "$out/$3.ppm"; echo "$1 frame $2 -> $out/$3.ppm"; }
grab galaga88 600 title-galaga88
grab galaga88 2000 play-galaga88       # the fighter under a formation entering the stage
grab pacmania-title 3300 title-pacmania
grab pacmania 2200 play-pacmania       # Pac-Man in Block Town
grab splatter 300 title-splatter
grab splatter 1800 play-splatter       # Rick in the cellar
grab dspirit 300 title-dspirit
grab dspirit 2400 play-dspirit         # the dragon over the river
grab shadowld-title 240 title-shadowld
grab shadowld 1600 play-shadowld       # Tarosuke on the mountain path
grab dangseed-title 1140 title-dangseed
grab dangseed 2400 play-dangseed       # the fighter between two blue rings
