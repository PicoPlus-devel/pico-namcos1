#!/usr/bin/env bash
# Build the host harness:
#   hosttest/ns1_host   - the Namco System 1 core (CPUs, MMU, video, sound, ROM loader)
#
# The core in namcos1/ has no Pico dependencies; this compiles it for Linux
# with ASan. Drop -fsanitize=address (and use -O2) for timing measurements:
#   OPT="-O2" hosttest/build.sh
set -euo pipefail
cd "$(dirname "$0")/.."

OPT=${OPT:--O1 -g -fsanitize=address -fno-omit-frame-pointer}
COMMON=(
  $OPT -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare
  -D_DEFAULT_SOURCE ${DEFS:-}
  -I namcos1 -I namcos1/cpu -I third_party/miniz
  -DMINIZ_NO_STDIO -DMINIZ_NO_TIME -DMINIZ_NO_ARCHIVE_APIS -DMINIZ_NO_DEFLATE_APIS
  -DMINIZ_NO_ZLIB_APIS -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES
)
OBJ=hosttest/obj
mkdir -p $OBJ
objs=()
for f in namcos1/ns1_sets.c namcos1/ns1_load.c namcos1/romload.c namcos1/ns1_video.c namcos1/ns1_sound.c \
         namcos1/ym2151.c third_party/miniz/miniz.c hosttest/ns1_host.c; do
  o=$OBJ/$(basename "${f%.*}").o
  gcc -std=gnu11 "${COMMON[@]}" -c "$f" -o "$o"
  objs+=("$o")
done
for f in namcos1/ns1.cpp namcos1/cpu/m6809.cpp namcos1/cpu/hd63701.cpp; do
  o=$OBJ/$(basename "${f%.*}").o
  g++ -std=gnu++17 "${COMMON[@]}" -c "$f" -o "$o"
  objs+=("$o")
done
g++ "${COMMON[@]}" -o hosttest/ns1_host "${objs[@]}"
echo "built hosttest/ns1_host"
