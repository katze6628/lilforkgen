#!/bin/bash
# LILFORKgen: the shaders that depend on the output size, compiled for a 2560x1440 (or 1920x1080) swapchain
# (gfx1030 wave32, RADV with RADV_FORCE_FAMILY=navi21). Writes only the *_$SX files:
#   source/vg/out/vg_{maska,maska4,maskb,maskc,guard,blur}_$SX.{bin,cache,txt}
#   source/gen/{ovmenu,overlay}_$SX.{bin,cache,txt}
# Then: cd source/gen && python mk_kernel_k.py ../vg/out vg_guard_$SX GDK1440 guard_k_$SX.h
#   and python mk_kernel_k.py ../vg/out vg_maska4_$SX MSK1440 mask_k_$SX.h (MSK1080 for 1080)
# Linux: bash source/shaders/compile1440.sh
set -e
SRC="$(cd "$(dirname "$0")/.." && pwd)"
T=$(mktemp -d)
cp -r "$SRC/vg" "$SRC/gen" "$SRC/shaders" "$T/"
export RADV_PERFTEST=cswave32 RADV_FORCE_FAMILY=navi21 VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/radeon_icd.json
OW=${1:-2560}; OH=${2:-1440}; SX=${3:-1440}; OVS=${4:-0.6667}   # (1080p) bash compile1440.sh 1920 1080 1080 0.5
D="-DOUT_W=$OW -DOUT_H=$OH"
c() { # pasta nome spv bindings push spec
  RADV_DEBUG=shaders MESA_SHADER_CACHE_DISABLE=true python3 "$T/shaders/radvc.py" $3 $4 $5 "$6" > $1/$2.txt 2>&1
  python3 "$T/shaders/disasm2bin.py" $1/$2.txt $1/$2.bin > /dev/null
  RADVC_CACHE=$1/$2.cache python3 "$T/shaders/radvc.py" $3 $4 $5 "$6" > /dev/null 2>&1
  printf "%-16s %6s bytes  scratch=%s\n" $2 $(stat -c %s $1/$2.bin) $(grep -c 'scratch_' $1/$2.txt || true)
}
cd "$T/vg"
for X in vg_maska vg_maska4 vg_maskb vg_maskc vg_guard vg_blur; do glslangValidator -V --target-env vulkan1.1 $D $X.comp -o $T/$X.spv > /dev/null; done
c "$SRC/vg/out" vg_maska_$SX $T/vg_maska.spv 0,2,2,2,7,7 8 ""
c "$SRC/vg/out" vg_maska4_$SX $T/vg_maska4.spv 0,2,2,2,7,7 8 ""   # (LILFORKgen) swapped in by the injector
c "$SRC/vg/out" vg_maskb_$SX $T/vg_maskb.spv 7 8 ""
c "$SRC/vg/out" vg_maskc_$SX $T/vg_maskc.spv 7 8 ""
c "$SRC/vg/out" vg_guard_$SX $T/vg_guard.spv 0,2,2,2,2,2,2,7,7,3,7 8 ""
c "$SRC/vg/out" vg_blur_$SX  $T/vg_blur.spv  2,2,7,7,3,2 8 ""
cd "$T/gen"
glslangValidator -V $D ovmenu.comp -o $T/ovmenu.spv > /dev/null
c "$SRC/gen" ovmenu_$SX $T/ovmenu.spv 3,7,7 0 ""
glslangValidator -V -DOVS=$OVS overlay.comp -o $T/overlay.spv > /dev/null   # FPS counter at 2/3 (4K pixels -> 1440p)
c "$SRC/gen" overlay_$SX $T/overlay.spv 3 12 ""
rm -rf "$T"
