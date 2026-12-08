/* LILFORKgen - quick check of /data/lfg/lossless.pack in the launcher, before the game starts.
 * Same rules as lp_pack_load (mihawk/lsfg_build.h): magic, ABI, size == header, and the 1440p and 1080p parts that
 * sit inside the 4K head (the head's "reserved" says where they start; each part's "reserved" is its height).
 * Only reads the file. Returns 1 when the pack is usable at 1440p and 1080p, else 0 with a short reason in 'why'. */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "../lsfg/lsfg_types.h"

static int lfg_pack_check(const char *path, char *why, size_t whysz) {
  FILE *pf = fopen(path, "rb"); if (!pf) { snprintf(why, whysz, "missing"); return 0; }
  fseek(pf, 0, SEEK_END); long sz = ftell(pf); fseek(pf, 0, SEEK_SET);
  if (sz < (long)sizeof(struct lp_pack_head) || sz > (8 << 20)) { fclose(pf); snprintf(why, whysz, "damaged (size %ld)", sz); return 0; }
  unsigned char *b = malloc((size_t)sz);
  if (!b || fread(b, 1, (size_t)sz, pf) != (size_t)sz) { fclose(pf); free(b); snprintf(why, whysz, "could not be read"); return 0; }
  fclose(pf);
  #define AL4(x) (((x) + 3u) & ~3u)
  #define NEED(h) (sizeof h + (uint64_t)h.nkernels * sizeof(struct lp_kernel) + (uint64_t)h.nimages * sizeof(struct lp_image) + (uint64_t)h.npasses * sizeof(struct lp_pass) \
                   + AL4((uint64_t)h.nhipatch * 4) + AL4((uint64_t)h.consts_len) + AL4((uint64_t)h.code_len))
  struct lp_pack_head h; memcpy(&h, b, sizeof h);
  int ok = 0;
  if (memcmp(h.magic, LPZ_PACK_MAGIC, 8)) snprintf(why, whysz, "is not a Lossless pack");
  else if (h.abi != LPZ_PACK_ABI) snprintf(why, whysz, "has the wrong version (%u, needs %u)", h.abi, LPZ_PACK_ABI);
  else if (!h.nkernels || !h.npasses || NEED(h) != (uint64_t)sz) snprintf(why, whysz, "is damaged");
  else if (!h.reserved) snprintf(why, whysz, "has no 1440p/1080p part (old builder)");
  else {
    uint64_t code0 = NEED(h) - AL4((uint64_t)h.code_len), at = h.reserved; int has1440 = 0, has1080 = 0;
    if (at < code0 || at >= (uint64_t)sz || (at & 3)) snprintf(why, whysz, "is damaged (parts)");
    else {
      while (at + sizeof h <= (uint64_t)sz) {
        struct lp_pack_head p; memcpy(&p, b + at, sizeof p);
        if (memcmp(p.magic, LPZ_PACK_MAGIC, 8) || p.abi != LPZ_PACK_ABI || !p.nkernels || !p.npasses) break;
        uint64_t need = NEED(p); if (at + need > (uint64_t)sz) break;
        if (p.reserved == 1440) has1440 = 1; else if (p.reserved == 1080) has1080 = 1;
        at += need;
      }
      if (has1440 && has1080) { ok = 1; snprintf(why, whysz, "ok (1440p + 1080p)"); }
      else snprintf(why, whysz, "has no %s part (old builder)", !has1440 ? "1440p" : "1080p");
    }
  }
  #undef NEED
  #undef AL4
  free(b);
  return ok;
}
