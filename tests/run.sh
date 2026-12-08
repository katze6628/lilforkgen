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
echo "== pack build (mklsfg.py)"; sh pack_build/run.sh
