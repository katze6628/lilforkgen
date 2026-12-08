#!/bin/sh
# LILFORKgen PC tests. Builds the settings/menu tests and runs them.
# Writes /data/lfg/config.txt on this machine (needs permission to create /data/lfg).
set -eu
cd "$(dirname "$0")"
CC="${CC:-cc}"
FLAGS="-std=gnu11 -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -I stub -g"
$CC $FLAGS -o test_settings test_settings.c -lm
echo "== settings and menu"; ./test_settings
$CC -std=gnu11 -Wall -o test_pack test_pack.c
echo "== pack check"; ./test_pack
echo "== pack build (mklsfg.py)"; mkdir -p pack.out; PACK_OUT="$PWD/pack.out" sh pack_build/run.sh
$CC -std=gnu11 -Wall -O2 -o gpu_work gpu_work.c
echo "== GPU work per frame"; ./gpu_work pack.out
echo "== block mask, 4 threads per block"; sh maska/run.sh
