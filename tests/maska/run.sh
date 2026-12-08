#!/bin/sh
# LILFORKgen PC test: vg_maska4 (block mask, 4 threads per block) against vg_maska (1 thread per block), bit for bit, on a
# software GPU (Mesa lavapipe). Needs glslangValidator, the Vulkan headers and lavapipe (Ubuntu: glslang-tools libvulkan-dev
# mesa-vulkan-drivers); skipped without them. Cases: 1440p and 1080p output, full and 80% dynamic resolution.
set -eu
cd "$(dirname "$0")"
LVP=/usr/share/vulkan/icd.d/lvp_icd.json
if ! command -v glslangValidator >/dev/null 2>&1 || [ ! -f /usr/include/vulkan/vulkan.h ] || [ ! -f "$LVP" ]; then
  echo "maska: skipped (no glslangValidator, Vulkan headers or lavapipe)"; exit 0; fi
${CC:-cc} -std=gnu11 -O2 -Wall -o maska_eq maska_eq.c -lvulkan -lm
V=../../source/vg; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fails=0
one() {   # OUT_W OUT_H TW TH MREF EW EH RW RH
  glslangValidator -V --target-env vulkan1.1 -DOUT_W=$1 -DOUT_H=$2 $V/vg_maska.comp -o "$T/old.spv" >/dev/null
  glslangValidator -V --target-env vulkan1.1 -DOUT_W=$1 -DOUT_H=$2 $V/vg_maska4.comp -o "$T/new.spv" >/dev/null
  VK_ICD_FILENAMES=$LVP ./maska_eq "$T/old.spv" "$T/new.spv" $1 $3 $4 $5 $6 $7 $8 $9 || fails=$((fails + 1))
}
one 2560 1440 320 180 1000000 2304 1296 2304 1296
one 2560 1440 320 180 1000000 2304 1296 1843 1036
one 1920 1080 288 162 850000 1728 972 1728 972
one 1920 1080 288 162 850000 1728 972 1382 777
[ $fails -eq 0 ] && echo "maska: ok (the same mask, bit for bit)" || { echo "maska: FAILED"; exit 1; }
