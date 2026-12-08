/* LILFORKgen PC test and measurement: GPU work per frame, LPZ Framegen v1.3.6 versus LILFORKgen, on the same pack.
 *
 * Reads the 1440p and 1080p parts that tests/pack_build makes (the real pass list of the LFG Builder; only the LSFG shader
 * code is made up, which does not change the passes). Walks the passes in the order the frame gen puts them in its list
 * (the filters of lp_build_stream in source/gen/lsfg_build.h, repeated here) and counts per generated frame:
 *   - LPZ Framegen v1.3.6: every pass is followed by a full barrier (wait for the whole GPU + cache flush); motion blur
 *     runs (and returns at once); the capture section is copied into the game's list and skipped by a jump;
 *   - LILFORKgen: the same order, with source/gen/gpu_plan.h deciding which passes are left out and where barriers go.
 * With the menu closed the later menu passes are skipped by a NOP (the section at the end of the list), so they are
 * counted out on that line.
 * Then it checks, with its own pairwise test (not the gpu_plan.h code), that no two passes between two barriers touch
 * the same resource where one of them writes it. Fails if that ever happens. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../source/gen/gpu_plan.h"

static const struct lp_kernel *K; static const struct lp_pass *PS; static uint32_t NP;
/* the same tests as lsfg_build.h */
static int is_ov(const struct lp_pass *p) { return K[p->k].npush == 3 && p->nbind == 1 && p->type[0] == 'I'; }
static int is_menu(const struct lp_pass *p) { return p->nbind >= 2 && p->type[0] == 'I' && p->type[1] == 'B' && p->ref[1] == -11; }
static int ov_skip(const struct lp_pass *p) {
  if (p->mode == 4) return 0;
  if ((is_ov(p) || is_menu(p)) && p->ref[0] == -1) return 1;
  return K[p->k].npush == 6 && p->nbind == 2 && p->ref[1] == -1;
}
static int H;   /* history slot of the list being walked */
static int in_list(uint32_t i) { const struct lp_pass *p = &PS[i];
  return !(p->mode == 4 || ov_skip(p) || p->mode == 8 || (p->mode >= 5 && p->mode <= 7 && p->mode != 5 + H)) && !gp_left_out(p); }
/* the frame list for history slot h: pass indexes in order. lf = 1: LILFORKgen's list (copies nobody reads left out, the
 * later menu passes together at the end; *skip_from = where the section skipped while the menu is closed starts) */
static int order(int h, int *out, int lf, int *skip_from) {
  H = h;
  int n = 0, got_ov = 0, got_mn = 0, late[8], nl = 0;
  for (uint32_t i = 0; i < NP; i++) { const struct lp_pass *p = &PS[i];   /* counter and menu on the current frame first */
    if (p->mode == 4 || p->ref[0] != -2) continue;
    int ovp = is_ov(p), mn = !ovp && is_menu(p);
    if ((!ovp || got_ov) && (!mn || got_mn)) continue;
    out[n++] = (int)i; if (ovp) got_ov = 1; else got_mn = 1; }
  for (uint32_t i = 0; i < NP; i++) { const struct lp_pass *p = &PS[i];
    if (p->mode == 4 || ov_skip(p) || p->mode == 8 || (p->mode >= 5 && p->mode <= 7 && p->mode != 5 + h)) continue;
    if (lf && in_list(i) && gp_unread_copy(PS, NP, i, (int)K[p->k].npush, in_list)) continue;
    if (lf && K[p->k].npush == 0 && is_menu(p) && nl < 4) { late[nl++] = (int)i; continue; }
    out[n++] = (int)i; }
  *skip_from = n;
  for (int j = 0; j < nl; j++) out[n++] = late[j];
  return n;
}
static double threads(const struct lp_pass *p) { const struct lp_kernel *k = &K[p->k]; return (double)p->gx * p->gy * k->lx * k->ly * k->lz; }
/* LILFORKgen runs the block mask's 1st pass with 4 threads per block (vg_maska4, swapped in lsfg_build.h): 4 x the threads */
static int is_maska(const struct lp_pass *p) { return p->nbind == 6 && !memcmp(p->type, "PTTTBB", 6) && p->ref[1] == -20 && p->ref[2] == -21 && p->ref[3] == -22; }
static double lf_threads(const struct lp_pass *p) { return threads(p) * (is_maska(p) ? 4 : 1); }
static int words(const struct lp_pass *p) { return 25 + (int)K[p->k].npush; }   /* lp_emit: 4 register writes, dispatch, flush */
#define BARRIER_WORDS 15
/* own pairwise check: do a and b touch the same resource with at least one write? */
static int clash(const struct lp_pass *a, const struct lp_pass *b) {
  for (int i = 0; i < a->nbind; i++) for (int j = 0; j < b->nbind; j++) {
    if (a->type[i] == 'P' || b->type[j] == 'P' || a->ref[i] != b->ref[j]) continue;
    int wa = a->type[i] == 'I' || (a->type[i] == 'B' && a->ref[i] != -11), wb = b->type[j] == 'I' || (b->type[j] == 'B' && b->ref[j] != -11);
    if (wa || wb) return 1; }
  return 0;
}
static int fails;
static void part(const char *path, const char *name) {
  FILE *f = fopen(path, "rb"); if (!f) { printf("FAIL no %s (run tests/pack_build/run.sh with PACK_OUT)\n", path); fails++; return; }
  static unsigned char b[1 << 20]; size_t sz = fread(b, 1, sizeof b, f); fclose(f);
  struct lp_pack_head hd; memcpy(&hd, b, sizeof hd);
  if (sz < sizeof hd || memcmp(hd.magic, LPZ_PACK_MAGIC, 8)) { printf("FAIL %s: not a pack\n", path); fails++; return; }
  K = (const struct lp_kernel *)(b + sizeof hd);
  PS = (const struct lp_pass *)((const unsigned char *)(K + hd.nkernels) + hd.nimages * sizeof(struct lp_image)); NP = hd.npasses;
  double up_d = 0, up_b = 0, up_t = 0, up_w = 0, lf_d = 0, lf_b = 0, lf_t = 0, lf_w = 0, lf_mt = 0, maxbatch = 0;
  int ord[4096];
  for (int h = 0; h < 3; h++) {
    int sf; int n = order(h, ord, 0, &sf);
    up_b += 1; up_w += BARRIER_WORDS;   /* barrier at the start of the list */
    for (int x = 0; x < n; x++) { const struct lp_pass *p = &PS[ord[x]];
      up_w += words(p) + BARRIER_WORDS;              /* copied every frame, the capture section too */
      if (p->cap) continue;                           /* skipped on the GPU by a jump */
      up_d++; up_b++; up_t += threads(p); }
    n = order(h, ord, 1, &sf);
    lf_b += 1; lf_w += BARRIER_WORDS;
    struct gp_hz hz = {{0}, {0}, 0, 0}; int start = -1;
    for (int x = 0; x < n; x++) { const struct lp_pass *p = &PS[ord[x]];
      if (gp_left_out(p)) continue;
      if (gp_before(&hz, p)) { lf_b++; lf_w += BARRIER_WORDS; start = x; }
      if (start < 0) start = x;
      for (int y = start; y < x; y++) if (!gp_left_out(&PS[ord[y]]) && clash(&PS[ord[y]], p)) {
        printf("FAIL %s h=%d: passes %d and %d run together but share a resource\n", name, h, ord[y], ord[x]); fails++; }
      if (x - start + 1 > maxbatch) maxbatch = x - start + 1;
      lf_d++; lf_t += lf_threads(p); lf_w += words(p); if (x >= sf) lf_mt += lf_threads(p); }
    lf_b += 1; lf_w += BARRIER_WORDS;   /* barrier at the end of the list */
  }
  up_d /= 3; up_b /= 3; up_t /= 3; up_w /= 3; lf_d /= 3; lf_b /= 3; lf_t /= 3; lf_w /= 3; lf_mt /= 3;
  printf("%s, per generated frame         LPZ Framegen 1.3.6   LILFORKgen   change\n", name);
  printf("  GPU passes                        %10.0f   %10.0f   %+5.0f%%\n", up_d, lf_d, 100 * (lf_d / up_d - 1));
  printf("  full GPU waits (barriers)         %10.0f   %10.0f   %+5.0f%%\n", up_b, lf_b, 100 * (lf_b / up_b - 1));
  printf("  GPU threads (millions)            %10.2f   %10.2f   %+5.0f%%\n", up_t / 1e6, lf_t / 1e6, 100 * (lf_t / up_t - 1));
  printf("  GPU threads, menu closed (millions) %8.2f   %10.2f   %+5.0f%%\n", up_t / 1e6, (lf_t - lf_mt) / 1e6, 100 * ((lf_t - lf_mt) / up_t - 1));
  printf("  command words copied into the game %9.0f   %10.0f   %+5.0f%%\n", up_w, lf_w, 100 * (lf_w / up_w - 1));
  printf("  most passes between two waits     %10d   %10.0f\n", 1, maxbatch);
  if (lf_b > up_b || lf_d > up_d) { printf("FAIL %s: more work than LPZ Framegen\n", name); fails++; }
}
int main(int argc, char **argv) {
  const char *dir = argc > 1 ? argv[1] : ".";
  char p[512];
  snprintf(p, sizeof p, "%s/lsfg_pipe_lg1440.pack", dir); part(p, "1440p");
  snprintf(p, sizeof p, "%s/lsfg_pipe_lg1080.pack", dir); part(p, "1080p");
  printf("gpu work: %s\n", fails ? "FAILED" : "ok (no shared resource between passes that run together)");
  return fails != 0;
}
