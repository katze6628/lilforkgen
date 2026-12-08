/* Types of the Lossless pack (lossless.pack, made by mklsfg.py in the LFG Builder) */
#pragma once
#include <stdint.h>
struct lp_kernel { uint32_t off, rsrc1, rsrc2, lx, ly, lz, npush, scratch, psbc; };   /* scratch: bytes per wave */
struct lp_image { uint32_t off, size, w, h, fmt, sw; };   /* sw: 27 tiled, 0 linear */
struct lp_pass { uint8_t k, mode, nbind, cap;   /* cap: pass of the capture section */ uint16_t gx, gy; char type[16]; int16_t ref[16]; uint32_t push[6]; };
struct lp_pipe {
  const struct lp_kernel *kernels; const struct lp_image *images; const struct lp_pass *passes;
  const uint32_t *hipatch; const unsigned char *consts; const unsigned char *code;
  uint32_t nkernels, nimages, npasses, nhipatch, consts_len, code_len;
  uint64_t off_tables, off_mark, off_const, off_stream, off_ui, off_images, total;
  int flow_w, flow_h, null_img, nvar, table_sz, flow_pct;
  uint64_t off_scratch; uint32_t scr_waves, scr_wave, quality;   /* per-buffer spill (quality mode) */
  int cap_img[8], cap_w, cap_h, cap_x, cap_y, need_ext;   /* need_ext: uses the game's textures (-20/-21) */
};

/* ---- Lossless pack (lossless.pack, built on a PC from the player's Lossless.dll; see mklsfg.py) */
#define LPZ_PACK_MAGIC "LPZPACK1"
#define LPZ_PACK_ABI 2u          /* changes when the elf stops understanding old packs (format or passes it expects) */
struct lp_pack_head {            /* 8 + 4 + 4, then the lp_pipe scalars in the same order */
  char magic[8]; uint32_t abi, reserved;
  uint32_t nkernels, nimages, npasses, nhipatch, consts_len, code_len;
  uint64_t off_tables, off_mark, off_const, off_stream, off_ui, off_images, total;
  int32_t flow_w, flow_h, null_img, nvar, table_sz, flow_pct;
  uint64_t off_scratch; uint32_t scr_waves, scr_wave, quality, pad0;
  int32_t cap_img[8], cap_w, cap_h, cap_x, cap_y, need_ext, pad1;
};
