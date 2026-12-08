/* LILFORKgen: less GPU work per frame. Plain C on the pack's pass list (no PS5 calls), so tests/gpu_work.c runs the same
 * code on a PC.
 *
 * 1. Passes left out of the frame list:
 *    - motion blur (vg_blur, twice per frame, full screen): always off in LILFORKgen, the shader only returned;
 *    - the diagnostic capture section (6 passes): nothing asks for captures any more, it was only copied and skipped.
 * 2. Barriers only where needed. LPZ Framegen waits for the whole GPU (and flushes its caches) after EVERY pass. Here a
 *    pass waits only when it reads something written since the last wait, or writes something read or written since then.
 *    Independent passes (for example the 7 mip levels of each LSFG stage) then run side by side.
 *    Resources: pack images (index >= 0); the game's display buffers (-1 previous, -2 current, -3 generated) and other
 *    buffers: read and write; the game's own textures (-20..-29, 'T'): read only; constants ('U'): read only; the menu
 *    buffer (-11) only changes on the CPU between frames, so the GPU only reads it. Storage images ('I') and buffers ('B')
 *    always count as read AND write (conservative). Samplers ('P') are no resource.
 * 3. Copies nobody reads. A box copy (2 storage images, 6 pushes) into a pack image that no other pass in the same list
 *    touches is left out. LPZ Framegen saved the clean pixels under the FPS counter and the menu (images 1 and 2) to put
 *    them back on the previous frame; that put-back is skipped since (0019) draws on the current frame first, so the two
 *    saves (about 0.8 million GPU threads per frame at 1440p) wrote images nothing read. */
#pragma once
#include "../lsfg/lsfg_types.h"

/* motion blur: vectors, HUD layer, buffer, menu buffer, target, depth */
static int gp_is_blur(const struct lp_pass *p) {
  return p->nbind == 6 && p->type[0] == 'T' && p->type[1] == 'T' && p->type[2] == 'B' && p->type[3] == 'B' && p->type[4] == 'I' &&
         p->type[5] == 'T' && p->ref[0] == -20 && p->ref[1] == -22 && p->ref[3] == -11;
}
static int gp_left_out(const struct lp_pass *p) { return p->cap || gp_is_blur(p); }

/* in_list(j) = pass j is in this list. Any other pass in the list with the image in a binding counts as a reader. */
static int gp_unread_copy(const struct lp_pass *ps, uint32_t n, uint32_t i, int npush, int (*in_list)(uint32_t j)) {
  const struct lp_pass *p = &ps[i];
  if (npush != 6 || p->nbind != 2 || p->type[0] != 'I' || p->type[1] != 'I' || p->ref[1] < 0) return 0;
  for (uint32_t j = 0; j < n; j++) {
    if (j == i || !in_list(j)) continue;
    for (int b = 0; b < ps[j].nbind && b < 16; b++) if (ps[j].type[b] != 'P' && ps[j].ref[b] == p->ref[1]) return 0;
  }
  return 1;
}

#define GP_MAX 64
struct gp_hz { int16_t r[GP_MAX], w[GP_MAX]; int nr, nw; };
static int gp_in(const int16_t *a, int n, int16_t x) { for (int i = 0; i < n; i++) if (a[i] == x) return 1; return 0; }
/* does this binding write? */
static int gp_writes(char t, int16_t ref) { return t == 'I' || (t == 'B' && ref != -11); }
/* 1 = the pass must wait for the work before it */
static int gp_conflict(const struct gp_hz *z, const struct lp_pass *p) {
  if (z->nr + p->nbind > GP_MAX || z->nw + p->nbind > GP_MAX) return 1;   /* full: wait (always safe) */
  for (int i = 0; i < p->nbind && i < 16; i++) {
    char t = p->type[i]; int16_t r = p->ref[i];
    if (t == 'P') continue;
    if (gp_in(z->w, z->nw, r)) return 1;                       /* reads or writes what was written: read after write / write after write */
    if (gp_writes(t, r) && gp_in(z->r, z->nr, r)) return 1;    /* writes what was read: write after read */
  }
  return 0;
}
static void gp_add(struct gp_hz *z, const struct lp_pass *p) {
  for (int i = 0; i < p->nbind && i < 16; i++) {
    char t = p->type[i]; int16_t r = p->ref[i];
    if (t == 'P') continue;
    if (gp_writes(t, r)) { if (!gp_in(z->w, z->nw, r)) z->w[z->nw++] = r; }
    else if (!gp_in(z->r, z->nr, r)) z->r[z->nr++] = r;
  }
}
/* before a pass: 1 = emit a barrier first (the set starts again with this pass) */
static int gp_before(struct gp_hz *z, const struct lp_pass *p) {
  int wait = gp_conflict(z, p);
  if (wait) z->nr = z->nw = 0;
  gp_add(z, p);
  return wait;
}
