#!/bin/bash
# LFG Builder: compiles psbc (embedded Mesa) to WebAssembly and links lpz_psbc_wasm.c. Linux, with emsdk in ~/emsdk
# and the psbc build in ${LPZB:-~/lpzb}.
set -e
P="$(cd "$(dirname "$0")" && pwd)"
source ~/emsdk/emsdk_env.sh > /dev/null 2>&1
cd "${LPZB:-$HOME/lpzb}"
if [ ! -d psbc_wasm ]; then
  cp -r psbc_ps5 psbc_wasm
  find psbc_wasm -name '*.o' -delete; rm -f psbc_wasm/libpsbc.a psbc_wasm/opengnm-psbc
fi
cd psbc_wasm
python3 "$P/patch_psbc_wasm.py"   # operating system changes for the web target
sed -e 's/^CC=.*/CC=emcc/' -e 's/^CXX=.*/CXX=em++/' -e 's/^LD=.*/LD=em++/' -e 's/^AR=.*/AR=emar/' \
    -e 's/ -g -fPIC / /g' -e 's/^LDFLAGS=.*/LDFLAGS=-lm/' -e 's/-D_GNU_SOURCE/-D_GNU_SOURCE -D__linux__=1/' config.mak > config.wasm.mak   # Mesa treats the web target as Linux (Emscripten imitates the Linux libc)
make -j"$(nproc)" CONFIG=config.wasm.mak libpsbc.a > /tmp/psbc_wasm_build.log 2>&1 || { echo BUILD_FAIL; grep ' error' /tmp/psbc_wasm_build.log | cut -c1-200 | sort | uniq -c | sort -rn | head -14; exit 1; }
ls -la libpsbc.a
emcc -O2 $(grep '^SHARED_FLAGS=' config.wasm.mak | sed 's/^SHARED_FLAGS=//') "$P/lpz_psbc_wasm.c" libpsbc.a -lm \
  -sDEFAULT_TO_CXX=1 -sMODULARIZE=1 -sEXPORT_NAME=LpzPsbc -sSINGLE_FILE=1 -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=268435456 -sSTACK_SIZE=8388608 \
  -sEXPORTED_FUNCTIONS=_lpz_compile,_malloc,_free -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPU32,stringToUTF8,lengthBytesUTF8 \
  -sENVIRONMENT=web,worker,node -o "$P/web/lpz_psbc.js" > /tmp/psbc_wasm_link.log 2>&1 || { echo LINK_FAIL; tail -15 /tmp/psbc_wasm_link.log | cut -c1-240; exit 1; }
ls -la "$P/web/lpz_psbc.js"; echo WASM_OK
