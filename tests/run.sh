#!/bin/sh
# LILFORKgen PC tests. Builds the settings/menu tests for both build profiles and runs them.
# Writes /data/lfg/config.txt on this machine (needs permission to create /data/lfg).
set -eu
cd "$(dirname "$0")"
CC="${CC:-cc}"
FLAGS="-std=gnu11 -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -I stub -g"
for P in stable upstream; do
  case $P in stable) D="-DLPZ_OFFLINE -DLPZ_STABLE -DLPZ_RUN_ONCE" ;; upstream) D="" ;; esac
  $CC $FLAGS $D -o "test_settings_$P" test_settings.c -lm
  echo "== $P"; "./test_settings_$P"
done
$CC -std=gnu11 -Wall -o test_pack test_pack.c
echo "== pack check"; ./test_pack
