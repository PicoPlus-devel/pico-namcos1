#!/usr/bin/env bash
# Makes carousel_art.c and carousel_art.h, the pictures of the set menu (the
# game carousel), from your own ROM sets (the sets are not part of this
# project, so neither are pictures of the games):
#
#   tools/carousel_frames.sh <romroot> <outdir>
#
# <romroot> holds the folders GALAGA88, PACMANIA, SPLATTER, DSPIRIT, SHADOWLD
# and DANGSEED as on the SD card. The host harness runs each game to its
# title screen, the frame tools/carousel.txt names, into <outdir>/<game>/;
# then pico_shared/tools/mkcarousel.py scales them to the carousel's pictures.
set -euo pipefail
cd "$(dirname "$0")/.."

[ $# -eq 2 ] || { sed -n 2,11p "$0"; exit 1; }
roms=$1
out=$2

[ -x hosttest/ns1_host ] || hosttest/build.sh

# shot <game> <frame>: that frame into $out/<game>, in the harness's default
# view (the vertical games upright)
shot() {
    mkdir -p "$out/$1"
    ./hosttest/ns1_host "$roms" "$1" "$(($2 + 1))" "$2" "$out/$1" > /dev/null 2>&1
    echo "$1 frame $2"
}
shot galaga88 600
shot pacmania 3300 # its title comes after the first demo
shot splatter 300
shot dspirit 300
shot shadowld 240
shot dangseed 1140

python3 pico_shared/tools/mkcarousel.py tools/carousel.txt "$out" .
