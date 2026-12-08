#!/bin/sh
# LILFORKgen: builds the payload with the ps5-payload-sdk.
#   PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk ./build.sh            -> out/lilforkgen.elf
# One build, no variants: offline, one game session, stable defaults.
# Steps: the blob (the routine that runs inside the game, source/gen/blob.c), source/patch (prepares the game) and
# source/gen (frame gen, embeds the blob) first, then source/launcher, which embeds both.
set -eu
S="${PS5_PAYLOAD_SDK:?set PS5_PAYLOAD_SDK to your ps5-payload-sdk folder}"
CC="$S/bin/prospero-clang"
ROOT="$(cd "$(dirname "$0")" && pwd)"
OUT="${OUT:-$ROOT/out}"
VERSION="${LPZ_VERSION:-lilfork-$(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null || echo dev)}"
CFLAGS="-O2 -Wall -Werror=implicit-function-declaration -Werror=return-type -Werror=incompatible-pointer-types -DLPZ_VERSION=\"$VERSION\" ${EXTRA_CFLAGS:-}"
LIBS="-lSceLibcInternal -lSceNet -lSceNotification -lSceRegMgr -lkernel_web"
mkdir -p "$OUT"
echo "== LILFORKgen $VERSION"
# The blob is built from source every time, so it always matches source/gen/state.h (the state it shares with gen).
echo "-- blob"
B="$OUT/blob"; mkdir -p "$B"
"$S/bin/clang" -target x86_64-unknown-none -ffreestanding -fPIE -mno-red-zone -fno-stack-protector -fno-builtin \
  -mgeneral-regs-only -fno-jump-tables -O2 -Wall -c "$ROOT/source/gen/blob.c" -o "$B/blob.o"
"$S/bin/ld.lld" -T "$ROOT/source/gen/blob.ld" -e mh_flip -o "$B/blob.elf" "$B/blob.o"
"$S/bin/llvm-objcopy" -O binary "$B/blob.elf" "$B/blob.bin"
"$S/bin/llvm-nm" "$B/blob.elf" | awk '$3=="mh_flip"{f=$1} $3=="mh_pad"{p=$1} $3=="mh_rate"{r=$1}
  END { if (f !~ /^0+$/ || p == "" || r == "") { print "blob: mh_flip must be at 0, mh_pad and mh_rate must exist" > "/dev/stderr"; exit 1 }
        printf "#define BLOB_PAD_OFF (0x%s)\n#define BLOB_RATE_OFF (0x%s)\n", p, r }' > "$B/blob_off.h"
{ printf 'static const unsigned char BLOB[%d] = {' "$(wc -c < "$B/blob.bin")"
  od -An -v -tu1 "$B/blob.bin" | tr -s ' \n' '  ' | sed 's/^ //; s/ $//; s/ /,/g'
  printf '};\n'; } > "$B/blob_bin.h"
echo "-- patch";    (cd "$ROOT/source/patch"    && $CC $CFLAGS -o "$OUT/patch.elf" main.c $LIBS)
echo "-- gen";      (cd "$ROOT/source/gen"      && $CC $CFLAGS -I"$B" -o "$OUT/gen.elf" main.c $LIBS)
echo "-- launcher"; (cd "$ROOT/source/launcher" && $CC $CFLAGS -DPATCH_ELF="$OUT/patch.elf" -DGEN_ELF="$OUT/gen.elf" -o "$OUT/lilforkgen.elf" main.c $LIBS)
ls -l "$OUT"
