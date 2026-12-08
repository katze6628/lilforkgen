#!/bin/sh
# LILFORKgen: builds the payload with the ps5-payload-sdk.
#   PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk ./build.sh            -> out/lilforkgen.elf
# One build, no variants: offline, one game session, stable defaults.
# Steps: boot3 (prepares the game) and the injector (frame gen) first, then the launcher that embeds both.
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
echo "-- boot3";    (cd "$ROOT/source/boot3"  && $CC $CFLAGS -o "$OUT/boot3.elf" main.c $LIBS)
echo "-- injector"; (cd "$ROOT/source/mihawk" && $CC $CFLAGS -DMODE=2 -DAUTO -DNO_LSFG -o "$OUT/mihawk.elf" main.c weights.c $LIBS)
echo "-- launcher"; (cd "$ROOT/source/auto"   && $CC $CFLAGS -DBOOT3_ELF="$OUT/boot3.elf" -DMIHAWK_ELF="$OUT/mihawk.elf" -o "$OUT/lilforkgen.elf" main.c $LIBS)
ls -l "$OUT"
