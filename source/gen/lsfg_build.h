/* Lossless + Guard: builds code, descriptor tables and command lists from the player's lossless.pack
 * (made by the LFG Builder with lsfg/mklsfg.py from the player's own Lossless.dll). No Lossless shader is in the program.
 * Included in main.c after tdesc/sh/barrier. */
#pragma once
#include "../lsfg/lsfg_types.h"
#include "gpu_plan.h"   /* (LILFORKgen) passes left out and barriers only where needed */
static struct lp_pipe LG50;   /* Lossless + Guard: empty until the player's pack is loaded (lp_pack_load) */
/* Loads /data/lfg/lossless.pack (built on a PC from the player's own Lossless.dll). 1 = ready.
 * (06/12) 1440p/1080p without breaking already released versions: the pack is still ONE 4K pack (old versions check
 * size == file and load only that). The 1440p and 1080p parts (each a whole pack, reserved = height) go
 * INSIDE the 4K code, after the real code; the 4K head's reserved says where they start in the file (0 = none).
 * The extra code is not used by any kernel (old versions only upload about 280 KB more). 'res': 0, 1440 or 1080. */
static unsigned char *g_pack_buf;   /* the pipe points inside it: freed only when loading again */
static int lp_pack_load(const char *path, char *why, size_t whysz, uint32_t res) {
  FILE *pf = fopen(path, "rb"); if (!pf) { snprintf(why, whysz, "no file"); return 0; }
  fseek(pf, 0, SEEK_END); long sz = ftell(pf); fseek(pf, 0, SEEK_SET);
  if (sz < (long)sizeof(struct lp_pack_head) || sz > (8 << 20)) { fclose(pf); snprintf(why, whysz, "bad size %ld", sz); return 0; }
  unsigned char *b = malloc((size_t)sz); if (!b || fread(b, 1, (size_t)sz, pf) != (size_t)sz) { fclose(pf); free(b); snprintf(why, whysz, "read error"); return 0; }
  fclose(pf);
  memset(&LG50, 0, sizeof LG50); free(g_pack_buf); g_pack_buf = 0;
  struct lp_pack_head h; uint64_t at = 0, need = 0, extra = 0;
  #define AL4(x) (((x) + 3u) & ~3u)
  #define NEED(h) (sizeof h + (uint64_t)h.nkernels * sizeof(struct lp_kernel) + (uint64_t)h.nimages * sizeof(struct lp_image) + (uint64_t)h.npasses * sizeof(struct lp_pass) \
                   + AL4((uint64_t)h.nhipatch * 4) + AL4((uint64_t)h.consts_len) + AL4((uint64_t)h.code_len))
  #define BAD(h, at, need) (!h.nkernels || !h.npasses || h.nkernels > 256 || h.nimages > 4096 || h.npasses > 4096 || at + need > (uint64_t)sz || h.total > (160ULL << 20))
  memcpy(&h, b, sizeof h);
  if (memcmp(h.magic, LPZ_PACK_MAGIC, 8)) { free(b); snprintf(why, whysz, "not a Lossless pack"); return 0; }
  if (h.abi != LPZ_PACK_ABI) { free(b); snprintf(why, whysz, "pack version %u, this LPZ needs %u", h.abi, LPZ_PACK_ABI); return 0; }
  need = NEED(h);
  if (BAD(h, 0, need) || need != (uint64_t)sz) { free(b); snprintf(why, whysz, "corrupt pack"); return 0; }
  extra = h.reserved;   /* where the 1440p/1080p parts start (inside the 4K code) */
  uint64_t code0 = need - AL4((uint64_t)h.code_len);   /* start of the 4K code in the file */
  if (extra && (extra < code0 || extra >= (uint64_t)sz || (extra & 3))) { free(b); snprintf(why, whysz, "corrupt pack (parts)"); return 0; }
  if (res) {
    int found = 0;
    for (at = extra; extra && at + sizeof h <= (uint64_t)sz; at += need) {
      memcpy(&h, b + at, sizeof h);
      if (memcmp(h.magic, LPZ_PACK_MAGIC, 8) || h.abi != LPZ_PACK_ABI) break;
      need = NEED(h);
      if (BAD(h, at, need)) { free(b); snprintf(why, whysz, "corrupt pack (%up part)", h.reserved); return 0; }
      if (h.reserved == res) { found = 1; break; }
    }
    if (!found) { free(b); snprintf(why, whysz, "no %up part: make a new lossless.pack", res); return 0; }
  } else if (extra) h.code_len = (uint32_t)(extra - code0);   /* 4K: only the real code (the other parts stay out) */
  #undef NEED
  #undef BAD
  unsigned char *q = b + at + sizeof h;
  LG50.kernels = (const struct lp_kernel *)q; q += h.nkernels * sizeof(struct lp_kernel);
  LG50.images = (const struct lp_image *)q;   q += h.nimages * sizeof(struct lp_image);
  LG50.passes = (const struct lp_pass *)q;    q += h.npasses * sizeof(struct lp_pass);
  LG50.hipatch = (const uint32_t *)q;         q += AL4(h.nhipatch * 4);
  LG50.consts = q;                            q += AL4(h.consts_len);
  LG50.code = q;
  #undef AL4
  for (uint32_t i = 0; i < h.npasses; i++) if (LG50.passes[i].k >= h.nkernels || LG50.passes[i].nbind > 16) { free(b); memset(&LG50, 0, sizeof LG50); snprintf(why, whysz, "corrupt pack (pass %u)", i); return 0; }
  LG50.nkernels = h.nkernels; LG50.nimages = h.nimages; LG50.npasses = h.npasses; LG50.nhipatch = h.nhipatch; LG50.consts_len = h.consts_len; LG50.code_len = h.code_len;
  LG50.off_tables = h.off_tables; LG50.off_mark = h.off_mark; LG50.off_const = h.off_const; LG50.off_stream = h.off_stream; LG50.off_ui = h.off_ui; LG50.off_images = h.off_images; LG50.total = h.total;
  LG50.flow_w = h.flow_w; LG50.flow_h = h.flow_h; LG50.null_img = h.null_img; LG50.nvar = h.nvar; LG50.table_sz = h.table_sz; LG50.flow_pct = h.flow_pct;
  LG50.off_scratch = h.off_scratch; LG50.scr_waves = h.scr_waves; LG50.scr_wave = h.scr_wave; LG50.quality = h.quality;
  for (int i = 0; i < 8; i++) LG50.cap_img[i] = h.cap_img[i];
  LG50.cap_w = h.cap_w; LG50.cap_h = h.cap_h; LG50.cap_x = h.cap_x; LG50.cap_y = h.cap_y; LG50.need_ext = h.need_ext;
  snprintf(why, whysz, "ok: %s, %u kernels, %u passes, %u bytes of code, %llu MiB", res == 1080 ? "1080p" : res == 1440 ? "1440p" : "4K", h.nkernels, h.npasses, h.code_len, (unsigned long long)(h.total >> 20));
  g_pack_buf = b;
  return 1;   /* (the buffer stays allocated: the pipe points inside it) */
}
#define LP_KIND 8   /* mh_state.pipe_kind of Lossless + Guard (the only pipe) */
#define LP_NVAR 3
static const struct lp_pipe *g_lp = &LG50;
/* output = the game's display buffers (the swapchain): 2560x1440 or 1920x1080 with game patch's saida. Read once at the start
 * from the game's own variables (lp_set_output). Anything else (4K) is refused before the frame gen is set up. */
static uint32_t g_out_w = 3840, g_out_h = 2160;
static int lp_out_1440(void) { return g_out_w == 2560 && g_out_h == 1440; }
static int lp_out_1080(void) { return g_out_w == 1920 && g_out_h == 1080; }
static int lp_out_small(void) { return lp_out_1440() || lp_out_1080(); }
static void lp_set_output(uint32_t w, uint32_t h) { g_out_w = w; g_out_h = h; }
/* Guard and FPS counter swapped at runtime (0021): the ones compiled for the output size (guard_k_1440.h / _1080.h) */
#define GDK_IS1440() lp_out_1440()
#define GDK_IS1080() lp_out_1080()
#define GDK_SEL(x) (GDK_IS1440() ? GDK1440_##x : GDK1080_##x)
#define OVK_SEL(x) (GDK_IS1440() ? OVK1440_##x : OVK1080_##x)
#define MSK_SEL(x) (GDK_IS1440() ? MSK1440_##x : MSK1080_##x)
#define OUT_SZ(a) (GDK_IS1440() ? sizeof a##1440_CODE : sizeof a##1080_CODE)
#define OUT_NHI(a) (GDK_IS1440() ? sizeof a##1440_HI / 2 : sizeof a##1080_HI / 2)
/* (0019) FPS counter: the pass (1 target image, 3 pushes) and the swap of its code for the new one (overlay_k_*.h) */
static int g_ovk = -1; static uint64_t g_ovk_off;
/* (0021) Guard: the pass (sampler, 6 textures, 2 buffers, the generated frame, the menu buffer) and the swap for the new one */
static int g_gdk = -1; static uint64_t g_gdk_off;
/* (LILFORKgen) the block mask's 1st pass (vg_maska): sampler, vectors, depth, HUD layer, 2 buffers; swapped for vg_maska4 */
static int g_msk = -1; static uint64_t g_msk_off;
static int lp_is_maska(const struct lp_pass *p) { return p->nbind == 6 && p->type[0] == 'P' && p->type[1] == 'T' && p->type[2] == 'T' && p->type[3] == 'T' &&
  p->type[4] == 'B' && p->type[5] == 'B' && p->ref[1] == -20 && p->ref[2] == -21 && p->ref[3] == -22; }
static int lp_is_guard(const struct lp_pass *p) { return p->nbind == 11 && p->type[9] == 'I' && p->ref[9] == -3 && p->ref[10] == -11 && p->ref[6] == -22; }
static int lp_is_ov(const struct lp_pass *p) { return g_lp->kernels[p->k].npush == 3 && p->nbind == 1 && p->type[0] == 'I'; }
/* does not touch the PREVIOUS frame because of the counter: it is on screen while the list runs (that was the flicker) */
/* (0027) the menu (text or panel): target image + menu buffer (-11) */
static int lp_is_menu(const struct lp_pass *p) { return p->nbind >= 2 && p->type[0] == 'I' && p->type[1] == 'B' && p->ref[1] == -11; }
static int lp_ov_skip(const struct lp_pass *p) {
  if (p->mode == 4) return 0;
  if ((lp_is_ov(p) || lp_is_menu(p)) && p->ref[0] == -1) return 1;               /* counter/menu drawn again on the previous frame */
  return g_lp->kernels[p->k].npush == 6 && p->nbind == 2 && p->ref[1] == -1;      /* boxcopy that cleaned the previous frame (counter and menu) */
}

static uint64_t lp_img_addr(int i) { return g_va + g_lp->off_images + g_lp->images[i].off; }
/* game textures found in memory (-20 motion vectors, -21 depth): read as 32_UINT */
#define NEXT 9   /* (7 and 8: HDR diagnostics - the vectors read WITHOUT compression and with descriptor 0x6b) */   /* 0 vectors, 1 depth, 2..5 candidates for the scene without HUD, 6 the other depth candidate */
static uint64_t g_ext_addr[NEXT]; static uint32_t g_ext_w[NEXT], g_ext_h[NEXT], g_ext_sw[NEXT], g_ext_desc[NEXT][8], g_ext_fmt[NEXT], g_ext_n[NEXT];
/* HDR: which of our RGBA8 images hold a SCREEN IMAGE (and so become 2:10:10:10 like the game's buffers)?
 * ONLY the crops saved
 * under the counter/menu (the boxcopy passes, 2 bindings and 6 pushes) - Lossless's internal images are real
 * RGBA8 (4 channels of 8 bits with network data); at 10 bits the 4th channel got 2 bits and the frame came out noisy. */
static int lp_is_disp_img(int ref) {
  for (uint32_t i = 0; i < g_lp->npasses; i++) { const struct lp_pass *p = &g_lp->passes[i];
    if (p->nbind == 2 && g_lp->kernels[p->k].npush == 6 && (p->ref[0] == ref || p->ref[1] == ref)) return 1; }
  return 0;
}
static void lp_image_desc(uint32_t *d, int ref, int k) {
  if (ref == -1) tdesc(d, g_game[1 - k], g_out_w, g_out_h, 1, g_disp_fmt, 27);       /* previous frame */
  else if (ref == -2) tdesc(d, g_game[k], g_out_w, g_out_h, 1, g_disp_fmt, 27);      /* current frame */
  else if (ref == -3) tdesc(d, g_gen, g_out_w, g_out_h, 1, g_disp_fmt, 27);   /* 3rd buffer (generated frame) */
  else if (ref <= -20 && ref > -20 - NEXT) {
    int e = -20 - ref;
    if (g_ext_addr[e]) { for (int j = 0; j < 8; j++) d[j] = g_ext_desc[e][j]; }   /* the game's own descriptor (with the compression) */
    else { const struct lp_image *im = &g_lp->images[g_lp->null_img]; tdesc(d, lp_img_addr(g_lp->null_img), im->w, im->h, 1, 20, im->sw); }
  }
  else { const struct lp_image *im = &g_lp->images[ref]; uint32_t ly = im->fmt >> 16;   /* layers in the high bits of the format */
         uint32_t fmt = im->fmt & 0xffffu;
         if (g_hdr && fmt == 56) {          /* HDR: our colour images are 10 bits like the display buffers */
           int cap = 0; for (int j = 0; j < 8; j++) if (g_lp->cap_img[j] && g_lp->cap_img[j] == ref) cap = 1;   /* captures: 8 bits (read on a PC) */
           if (!cap && lp_is_disp_img(ref)) fmt = g_disp_fmt;
         }
         tdesc(d, lp_img_addr(ref), im->w, im->h, ly ? ly : 1, fmt, im->sw); }
}
/* RADV layout: U (uniform) 16 B, P (sampler) 16 B, B (storage buffer) 16 B, T (sampled image) 64 B, I (storage image) 32 B;
 * images aligned to 32 B */
/* RADV order (radv_descriptor_set.c): two passes; the 1st takes the bindings with the "first" alignment
 * (16 if the LAST binding is an image (32), else 32), the 2nd the others; each aligned to its size */
static void lp_build_table(uint32_t *t, const struct lp_pass *p, int k) {
  uint32_t at = 0;
  if (g_lp->kernels[p->k].psbc) {   /* shader compiled by psbc: LPZ/psbc table (bindings in order; T/P as a 48-byte image+sampler) */
    for (int i = 0; i < p->nbind; i++) {
      char ty = p->type[i]; int ref = p->ref[i]; uint32_t *d = t + at / 4;
      if (ty == 'U') {
        uint64_t a = g_va + g_lp->off_const + (uint64_t)(-100 - ref) * 48;
        d[0] = (uint32_t)a; d[1] = (uint32_t)(a >> 32) & 0xffff; d[2] = 48; d[3] = 0x31016facu; at += 16;
      } else if (ty == 'B') {
        uint64_t a = ref >= 0 ? lp_img_addr(ref) : g_va + g_lp->off_ui; uint32_t sz = ref >= 0 ? g_lp->images[ref].size : 4096 + FONT_LEN;
        d[0] = (uint32_t)a; d[1] = (uint32_t)(a >> 32) & 0xffff; d[2] = sz; d[3] = 0x31016facu; at += 16;
      } else if (ty == 'P') {                             /* the sampler sits at +32 of the 48-byte block */
        uint32_t clamp = ref == 2 ? 2u : 6u; uint32_t *s = d + 8;
        for (int j = 0; j < 8; j++) d[j] = 0;
        s[0] = clamp | (clamp << 3) | (clamp << 6); s[1] = 0x00fff000u; s[2] = 0x09500000u; s[3] = ref == 1 ? (2u << 30) : 0u;
        at += 48;
      } else if (ty == 'T') { lp_image_desc(d, ref, k); for (int j = 8; j < 12; j++) d[j] = 0; at += 48; }
      else { lp_image_desc(d, ref, k); at += 32; }
    }
    return;
  }
  #define LP_ALIGN(c) (((c) == 'T' || (c) == 'I' || (c) == 'S') ? 32u : 16u)
  uint32_t first = p->nbind && LP_ALIGN(p->type[p->nbind - 1]) == 32u ? 16u : 32u;
  for (int pass = 0; pass < 2; pass++)
  for (int i = 0; i < p->nbind; i++) {
    char ty = p->type[i]; int ref = p->ref[i];
    if ((pass == 0) != (LP_ALIGN(ty) == first)) continue;
    if (ty == 'T' || ty == 'I' || ty == 'S') at = (at + 31) & ~31u;
    uint32_t *d = t + at / 4;
    if (ty == 'U') {                                    /* LSFG constants (48 bytes each) */
      uint64_t a = g_va + g_lp->off_const + (uint64_t)(-100 - ref) * 48;
      d[0] = (uint32_t)a; d[1] = (uint32_t)(a >> 32) & 0xffff; d[2] = 48; d[3] = 0x31016facu; at += 16;
    } else if (ty == 'B') {                             /* buffer: the menu's (text + font) or one of our images used raw */
      uint64_t a = ref >= 0 ? lp_img_addr(ref) : g_va + g_lp->off_ui; uint32_t sz = ref >= 0 ? g_lp->images[ref].size : 4096 + FONT_LEN;
      d[0] = (uint32_t)a; d[1] = (uint32_t)(a >> 32) & 0xffff; d[2] = sz; d[3] = 0x31016facu; at += 16;
    } else if (ty == 'P') {                             /* sampler linear: 0 borda preta, 1 borda branca, 2 borda (edge) */
      uint32_t clamp = ref == 2 ? 2u : 6u;
      d[0] = clamp | (clamp << 3) | (clamp << 6);
      d[1] = 0x00fff000u; d[2] = 0x09500000u;
      d[3] = ref == 1 ? (2u << 30) : 0u;                /* BORDER_COLOR_TYPE: 0 preto transparente, 2 branco */
      at += 16;
    } else if (ty == 'T') { lp_image_desc(d, ref, k); for (int j = 8; j < 16; j++) d[j] = 0; at += 64; }
    else if (ty == 'S') {                               /* image + sampler together: T# at +0, linear/clamp S# at +0x50 */
      lp_image_desc(d, ref, k); for (int j = 8; j < 20; j++) d[j] = 0;
      d[20] = 0x92u; d[21] = 0x00fff000u; d[22] = 0x09500000u; d[23] = 0; at += 0x60;
    }
    else { lp_image_desc(d, ref, k); at += 32; }
  }
}
/* one pass; the barrier is not here any more: lp_build_stream puts one BEFORE a pass only when gp_before says so */
static uint32_t *lp_emit(uint32_t *at, const struct lp_pass *p, uint64_t table, const uint32_t *push, int npush) {
  struct lp_kernel ko; const struct lp_kernel *kk = &g_lp->kernels[p->k];
  if (g_ovk >= 0 && p->k == (uint32_t)g_ovk) { ko = *kk; ko.off = (uint32_t)g_ovk_off; ko.rsrc1 = OVK_SEL(R1); ko.rsrc2 = OVK_SEL(R2); kk = &ko; }   /* (0019) new counter */
  else if (g_gdk >= 0 && p->k == (uint32_t)g_gdk) { ko = *kk; ko.off = (uint32_t)g_gdk_off; ko.rsrc1 = GDK_SEL(R1); ko.rsrc2 = GDK_SEL(R2); kk = &ko; }   /* (0021) Guard novo */
  else if (g_msk >= 0 && p->k == (uint32_t)g_msk) { ko = *kk; ko.off = (uint32_t)g_msk_off; ko.rsrc1 = MSK_SEL(R1); ko.rsrc2 = MSK_SEL(R2); ko.lz = 4; kk = &ko; }   /* (LILFORKgen) mask: 8 x 8 x 4 threads, same groups */
  uint64_t cva = g_va + kk->off;                         /* code at the start of the allocation */
  uint32_t v[16];
  v[0] = kk->lx; v[1] = kk->ly; v[2] = kk->lz;           at = sh(at, 0xb81c, 3, v);
  v[0] = (uint32_t)(cva >> 8); v[1] = (uint32_t)(cva >> 40); at = sh(at, 0xb830, 2, v);
  v[0] = kk->rsrc1; v[1] = kk->rsrc2;                    at = sh(at, 0xb848, 2, v);
  v[0] = 0; v[1] = 0; v[2] = (uint32_t)table;
  if (kk->scratch) {                                     /* per-buffer spill: scratch base in user SGPRs 0-1 */
    uint64_t sb = g_va + g_lp->off_scratch;
    v[0] = (uint32_t)sb; v[1] = ((uint32_t)(sb >> 32) & 0xffffu) | (1u << 31);   /* SWIZZLE_ENABLE */
  }
  int n = 3; for (int i = 0; i < npush; i++) v[n++] = push[i];
  g_push_at = at + 2 + 3;
  at = sh(at, 0xb900, n, v);
  at[0] = 0xc0000000u | (3u << 16) | (0x15u << 8);
  at[1] = p->gx; at[2] = p->gy; at[3] = 1; at[4] = 0x1u | 0x40u | 0x8000u; at += 5;
  at[0] = 0xc0000000u | (0x46u << 8); at[1] = 0x407u; at += 2;
  return at;
}
/* one frame's list: k = current buffer, h = history variant (frame % 3); solo = only counter+menu */
/* GPU clock (64 bits) written when the previous work ends: RELEASE_MEM with DATA_SEL = 3 */
static uint32_t *gpu_ts(uint32_t *at, uint64_t a) {
  at[0] = 0xc0000000u | (6u << 16) | (0x49u << 8); at[1] = (5u << 8) | 20u;
  at[2] = 0x60000000u; at[3] = (uint32_t)a; at[4] = (uint32_t)(a >> 32); at[5] = 0; at[6] = 0; at[7] = 0;
  return at + 8;
}
static int g_prof_pass[24], g_prof_n;   /* per-pass profile: pass index of each mark */
/* the passes one list runs (the filters below); lp_in_list reads them for gp_unread_copy */
static int g_il_solo, g_il_h;
static int lp_in_list(uint32_t i) {
  const struct lp_pass *p = &g_lp->passes[i];
  if (g_il_solo != (p->mode == 4)) return 0;
  if (!g_il_solo && lp_ov_skip(p)) return 0;                                   /* (0019) */
  if (p->mode == 8) return 0;                                                  /* game vectors: mode 8 = test stage only, 9 = full */
  if (p->mode >= 5 && p->mode <= 7 && p->mode != 5 + g_il_h) return 0;
  return !gp_left_out(p);                                                      /* (LILFORKgen) motion blur (always off) and the capture section */
}
/* mn[2]: (LILFORKgen) position and size (words) of one section with the menu passes that come after the frame gen (on the
 * generated frame and again on the current one; the one at the start, before the frame gen reads the current frame, stays).
 * They go together at the end of the list so one section holds them. While the menu is closed main.c hands this section to
 * LPZ's blob as its capture section (slot_cap), which the blob turns into a NOP that skips it: the menu shader only returned
 * then, but each pass still started ~0.8 million threads. The blob itself is LPZ's, unchanged. */
static uint32_t lp_build_stream(uint32_t *w, int k, int h, int solo, uint32_t *ov, uint32_t *ovn, uint32_t *mn) {
  uint64_t mk = g_va + g_lp->off_mark;
  uint32_t *at = w, v[4], val = 0x1000;
  at = barrier(at, mk, val++);
  if (!solo) at = gpu_ts(at, mk + 0x200);              /* time: start of our list (the game has already finished the frame) */
  /* ACQUIRE_MEM: invalidates the scalar (K$, where the descriptor tables live), vector and GL1 caches,
   * so a table rebuilt by the injector takes effect right away (e.g. game textures found later) */
  at[0] = 0xc0065800u; at[1] = 0; at[2] = 0xffffffffu; at[3] = 0xffffffu; at[4] = 0; at[5] = 0; at[6] = 0xa; at[7] = (1u << 7) | (1u << 8) | (1u << 9); at += 8;
  v[0] = 0; v[1] = 0; v[2] = 0;                         at = sh(at, 0xb810, 3, v);
  v[0] = 0;                                             at = sh(at, 0xb854, 1, v);
  v[0] = 0;                                             at = sh(at, 0xb8a0, 1, v);
  v[0] = 0xffffffffu; v[1] = 0xffffffffu;               at = sh(at, 0xb858, 2, v);
  v[0] = 0; v[1] = 0;                                   at = sh(at, 0xb864, 2, v);
  v[0] = 0; v[1] = 0; v[2] = 0; v[3] = 0;               at = sh(at, 0xb890, 4, v);
  uint64_t save = mk + 0x100;                          /* the game's COMPUTE_TMPRING_SIZE (saved and restored) */
  if (g_lp->scr_wave && !solo) {
    at[0] = 0xc0044000u; at[1] = 0u | (5u << 8) | (1u << 20); at[2] = 0xb860u >> 2; at[3] = 0;
    at[4] = (uint32_t)save; at[5] = (uint32_t)(save >> 32); at += 6;            /* COPY_DATA register -> memory */
    v[0] = g_lp->scr_waves | ((g_lp->scr_wave >> 10) << 12); at = sh(at, 0xb860, 1, v);
  }
  *ovn = 0; mn[0] = mn[1] = 0; int ts_mid = 0, nmn = 0; uint32_t mnl[4]; g_il_solo = solo; g_il_h = h;
  struct gp_hz hz = {{0}, {0}, 0, 0};   /* what the passes since the last barrier read and write */
  #define GP_WAIT(p) do { if (gp_before(&hz, (p))) at = barrier(at, mk, val++); } while (0)
  /* (0019) counter on the CURRENT frame first: the previous one already has the same counter, the frame gen sees a still box */
  if (!solo) { int got_ov = 0, got_mn = 0;   /* (0027) and the menu too: the first of each on the current frame */
    for (uint32_t i = 0; i < g_lp->npasses; i++) { const struct lp_pass *p = &g_lp->passes[i];
      if (p->mode == 4 || p->ref[0] != -2) continue;
      int ovp = lp_is_ov(p), mn = !ovp && lp_is_menu(p);
      if ((!ovp || got_ov) && (!mn || got_mn)) continue;
      static const uint32_t z3[3] = {0, 0, 0};
      GP_WAIT(p);
      at = lp_emit(at, p, g_va + g_lp->off_tables + ((uint64_t)(k * LP_NVAR + h) * g_lp->npasses + i) * (uint64_t)g_lp->table_sz, z3, ovp ? 3 : (int)g_lp->kernels[p->k].npush);
      if (ovp) { got_ov = 1; if (*ovn < 3) ov[(*ovn)++] = (uint32_t)(g_push_at - w); } else got_mn = 1;
    } }
  for (uint32_t i = 0; i < g_lp->npasses; i++) {
    const struct lp_pass *p = &g_lp->passes[i];
    if (!lp_in_list(i)) continue;
    if (gp_unread_copy(g_lp->passes, g_lp->npasses, i, (int)g_lp->kernels[p->k].npush, lp_in_list)) continue;   /* (LILFORKgen) saves nothing reads */
    uint64_t table = g_va + g_lp->off_tables + ((uint64_t)(k * LP_NVAR + h) * g_lp->npasses + i) * (uint64_t)g_lp->table_sz;
    static const uint32_t zero3[3] = {0, 0, 0};
    int npush = (int)g_lp->kernels[p->k].npush;           /* overlay: 3 pushes (values go in every frame) */
    if (npush == 0 && lp_is_menu(p) && nmn < 4) { mnl[nmn++] = i; continue; }   /* (LILFORKgen) menu: at the end, see above */
    if (!solo && !ts_mid && p->push[0] == 0xEEEE0001u) { at = gpu_ts(at, mk + 0x208); ts_mid = 1; }   /* time: start of the part with vectors */
    /* per-pass profile (30/11): GPU clock at the start of each pass from the part with vectors on (mk + 0x300...) */
    if (!solo && ts_mid && !p->cap && g_prof_n < 24) {
      int j = 0; while (j < g_prof_n && g_prof_pass[j] != (int)i) j++;
      if (j == g_prof_n) g_prof_pass[g_prof_n++] = (int)i;
      at = gpu_ts(at, mk + 0x300 + 8 * j);
    }
    uint32_t pext[6] = {2560, 1440, 0, 0, 0, 0};
    if (npush > 0 && npush <= 6) for (int j = 0; j < npush; j++) {    /* size of the game texture, swapped at runtime */
      uint32_t v = p->push[j]; pext[j] = v == 0xEEEE0001u ? g_ext_w[0] : v == 0xEEEE0002u ? g_ext_h[0] : v;
    }
    GP_WAIT(p);
    if (npush == 2 && (p->push[0] & 0xffff0000u) == 0xEEEE0000u) { at = lp_emit(at, p, table, pext, npush); continue; }
    pext[0] = p->push[0] ? p->push[0] : 2560; pext[1] = p->push[1] ? p->push[1] : 1440;   /* fixed push of the pass */
    if (npush == 2 && p->ref[0] <= -20 && p->ref[0] >= -21 && !(p->push[0] & 0x80000000u)) {   /* bit 31: push fixo (gravacao) */ int e = -20 - p->ref[0]; if (g_ext_w[e]) { pext[0] = g_ext_w[e]; pext[1] = g_ext_h[e]; } }
    at = lp_emit(at, p, table, npush == 6 ? p->push : npush == 2 ? pext : zero3, npush);   /* boxcopy: 6 fixed pushes */
    if (npush == 3 && *ovn < 3) ov[(*ovn)++] = (uint32_t)(g_push_at - w);
  }
  if (nmn) { uint32_t *s0 = at; static const uint32_t z0[3] = {0, 0, 0};
    for (int j = 0; j < nmn; j++) { const struct lp_pass *p = &g_lp->passes[mnl[j]];
      GP_WAIT(p);
      at = lp_emit(at, p, g_va + g_lp->off_tables + ((uint64_t)(k * LP_NVAR + h) * g_lp->npasses + mnl[j]) * (uint64_t)g_lp->table_sz, z0, 0); }
    mn[0] = (uint32_t)(s0 - w); mn[1] = (uint32_t)(at - s0); }
  #undef GP_WAIT
  at = barrier(at, mk, val++);                         /* all our work done before the game goes on (and before the restore below) */
  if (!solo) at = gpu_ts(at, mk + 0x210);              /* time: end of our list */
  if (g_lp->scr_wave && !solo) {                       /* LOAD_SH_REG: restores the game's value */
    at[0] = 0xc0035f00u; at[1] = (uint32_t)save; at[2] = (uint32_t)(save >> 32); at[3] = (0xb860u - 0xb000u) >> 2; at[4] = 1; at += 5;
  }
  return (uint32_t)(at - w);
}
