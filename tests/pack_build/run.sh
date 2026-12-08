#!/bin/sh
# LILFORKgen: checks that source/lsfg/mklsfg.py still builds exactly the same lossless.pack as the LFG Builder.
# Runs it the way builder/index.html does (1440p, 1080p, then the 4K head that carries both) with made-up LSFG shaders
# and compares SHA-256. The expected hashes come from the mklsfg.py inside builder/lpz_bundle.js; if a change to the pack
# is on purpose, rebuild the bundle (cd source && python3 -I packer/make_bundle.py, then move packer/web/lpz_bundle.js to
# builder/) and update them here.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"; SRC="$HERE/../../source"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
mkdir -p "$T/lsfg" "$T/sb"
cp "$SRC/lsfg/mklsfg.py" "$HERE/binds.py" "$HERE/spvinfo.py" "$T/lsfg/"
ln -s "$SRC/gen" "$T/gen"; ln -s "$SRC/vg" "$T/vg"
export LFG_REAL_LSFG="$SRC/lsfg"
python3 -I "$HERE/fake_psbc.py" "$T/sb"
cd "$T/lsfg"
run() { LSFG_PSBC=1 LSFG_PSBC_DIR="$T/sb" LSFG_GUARD=1 LSFG_PACK=1 LSFG_NAME=$1 LPZ_OUT=$2 LSFG_EXTRA=$3 python3 mklsfg.py > /dev/null; }
run LG1440 1440 ''; run LG1080 1080 ''; run LG50 '' lsfg_pipe_lg1440.pack,lsfg_pipe_lg1080.pack
fail=0
check() { got=$(sha256sum "$1" | cut -d' ' -f1); if [ "$got" = "$2" ]; then echo "ok   $1"; else echo "FAIL $1 ($got)"; fail=1; fi; }
check lsfg_pipe_lg1440.pack 10af4df05c269446e667370fda6ebd69c95da4fdbaab3f1c97979f66294b75b1
check lsfg_pipe_lg1080.pack 7dd550b7541d01683a4692cea9025a063963cf60b7fa0a40d22d2d465d81e530
check lsfg_pipe_lg50.pack 92577116626cbfe4e5fc58cb92c8c9f5c4130d649d56b0925cef263501e8dd3b
[ -n "${PACK_OUT:-}" ] && cp lsfg_pipe_lg1440.pack lsfg_pipe_lg1080.pack "$PACK_OUT/"   # for tests/gpu_work.c
exit $fail
