/* Frame gen injector for the game.
 * MODE=1 (snapshot): runs once and saves inputs and the generated frame to /data/lfg/mh/, to compare with a PC.
 * MODE=2 (live): frame gen on screen.
 * Log: /data/lfg/LFG_LOG.txt (0036: the same as the launcher and boot3) */
#include <signal.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <time.h>
#include <ps5/kernel.h>
#include "../shared/lpz_notify.h"
#include "state.h"
#include "../shared/vi_guard.h"   /* (0038) living together with VI-Patch (from Kuri - LPZ) */
#include "../shared/ehcave.h"    /* (0038) the blob lives at the end of the game's .eh_frame */
#include "../shared/power_state.h"   /* (0070) repouso chegando */
static uint64_t g_blob_addr;
#define MH_BLOB_ADDR g_blob_addr
#include "pipe.h"
#include "blob_bin.h"
#include "blob_off.h"
#include "font_bin.h"
#include "overlay_k.h"   /* (0019) new FPS counter */
#include "overlay_k_1440.h"   /* (1440p) the same counter at 2/3 (overlay.comp -DOVS) */
#include "overlay_k_1080.h"   /* (1080p) the same counter at 1/2 */
#include "guard_k.h"     /* (0021) Guard with the HUD that changes at 60 FPS */
#include "guard_k_1440.h" /* (1440p) the same Guard compiled for the 2560x1440 output */
#include "guard_k_1080.h" /* (1080p) the same Guard compiled for the 1920x1080 output */
#ifndef MODE
#define MODE 1
#endif
#define DUR 30
#ifndef NPASS_FOTO
#define NPASS_FOTO 99
#endif
_Static_assert(MP_OFF_STREAM == MH_OFF_STREAM, "stream");
extern const unsigned char WEIGHTS[];
extern const unsigned int WEIGHTS_LEN;

typedef struct { uint32_t app_id; uint64_t u1; uint32_t app_type; char title_id[10]; char u2[0x3c]; } app_info_t;
int sceKernelGetAppInfo(pid_t pid, app_info_t *info);
#ifndef LPZ_VERSION
#define LPZ_VERSION "v1.2.1"
#endif
static void notify(const char *msg) {
  char mv[300]; if (!strncmp(msg, "LILFORKgen", 10)) { snprintf(mv, sizeof mv, "LILFORKgen " LPZ_VERSION "%s", msg + 10); msg = mv; }   /* version in every notification */
  lpz_notify(msg);
}
/* (fix 0007) kernel panic when closing the game: every copy from/to game memory (loop, menu and web page) first checks
 * whether the process is exiting. Through sysctl (the layout of the start of kinfo_proc is the same on every firmware), no kernel
 * offsets. At the first sign the pid is marked and nothing touches it again. */
#include <errno.h>
#ifndef P_WEXIT
#define P_WEXIT 0x02000   /* sys/proc.h: saindo */
#endif
#ifndef SZOMB
#define SZOMB 5           /* sys/proc.h: zumbi */
#endif
#ifndef SSTOP
#define SSTOP 4           /* sys/proc.h: stopped or suspended */
#endif
#ifndef P_STOPPED
#define P_STOPPED (0x20000 | 0x40000 | 0x80000)   /* sys/proc.h: P_STOPPED_SIG | _TRACE | _SINGLE */
#endif
static pid_t g_gone_pid;
static int g_rest_stop;   /* (0070) exited because the PS5 was going into rest mode */
static int g_game_paused, g_last_stat, g_self_stop; static long g_last_flag;   /* g_self_stop: the injector itself froze the game */
/* 0 = running, 1 = stopped/suspended (0008: rest mode; wait without touching), 2 = exiting or closed (0007) */
static int game_state(pid_t pid) {
  if (pid <= 0) return 0;
  static union { struct kinfo_proc ki; char raw[4096]; } u; size_t sz = sizeof u;
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, pid};
  if (sysctl(mib, 4, &u, &sz, NULL, 0)) return errno == ESRCH ? 2 : 0;   /* gone: exiting; other error: does not block */
  if (sz < __builtin_offsetof(struct kinfo_proc, ki_stat) + 1) return 0;
  g_last_stat = u.ki.ki_stat; g_last_flag = u.ki.ki_flag;
  if ((u.ki.ki_flag & P_WEXIT) || u.ki.ki_stat == SZOMB) return 2;
  if (u.ki.ki_stat == SSTOP || (u.ki.ki_flag & P_STOPPED)) return 1;
  return 0;
}
static int game_blocked(pid_t pid) {   /* -1 = do not touch now */
  if (pid == g_gone_pid) return 1;
  int st = game_state(pid);
  if (st == 2) { g_gone_pid = pid; return 1; }
  if (st == 1 && !g_self_stop) { g_game_paused = 1; return 1; }
  return 0;
}
static int lpz_copyin(pid_t pid, const void *b, intptr_t a, size_t n) {
  if (game_blocked(pid)) return -1;
  return kernel_proc_copyin(pid, b, a, n);
}
static int lpz_copyout(pid_t pid, intptr_t a, void *b, size_t n) {
  if (game_blocked(pid)) return -1;
  return kernel_proc_copyout(pid, a, b, n);
}
#define kernel_proc_copyin lpz_copyin
#define kernel_proc_copyout lpz_copyout
#include "menu_logic.h"
#define WEB_IN_GAME 1
#include "web_menu.h"   /* (v1.2.1) the menu in the browser: http://<PS5 IP>:7979, changes right away (upstream builds only) */
static pid_t g_web_pid;
static void web_before(void) {}
static void web_after(void) { settings_save(); apply_live(g_web_pid); ui_push(g_web_pid); }
#ifndef LPZ_VERSION
#define LPZ_VERSION "v1.2.1"
#endif
/* (LILFORKgen) no player ID: an id.txt from older versions is deleted */
static void player_id_load(void) { remove("/data/lpz/id.txt"); remove("/data/lfg/id.txt"); }
/* (0011) session summary (filled in during the session) */
static int g_hdr;
static struct { int hz, pauses, pad_rc, rate_rc, enforced, prev_end; } g_diag = {0, 0, -1, -1, 0, -1};
/* (0042) the game is closing or has closed: no stop notification (closing the game is not a failure) */
static int game_gone(pid_t pid) {
  static union { struct kinfo_proc ki; char raw[4096]; } u; size_t sz = sizeof u;
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, pid};
  if (sysctl(mib, 4, &u, &sz, NULL, 0)) return 1;
  if (sz < __builtin_offsetof(struct kinfo_proc, ki_stat) + 1) return 0;
  return (u.ki.ki_flag & P_WEXIT) || u.ki.ki_stat == SZOMB;
}
static pid_t find_game(void) {
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0}; size_t sz = 0; pid_t found = -1;
  if (sysctl(mib, 4, NULL, &sz, NULL, 0)) return -1;
  sz += sz / 8;   /* headroom: new processes between the two calls */
  void *buf = malloc(sz); if (!buf) return -1;
  if (sysctl(mib, 4, buf, &sz, NULL, 0)) { free(buf); return -1; }   /* before, the buffer leaked on every attempt */
  for (char *p = buf, *end = (char *)buf + sz; p + sizeof(int) <= end;) { struct kinfo_proc *ki = (struct kinfo_proc *)p;
    if (ki->ki_structsize <= 0 || p + ki->ki_structsize > end) break;   /* size 0 or cut short: before this was an endless loop / out-of-bounds read */
    p += ki->ki_structsize;
    app_info_t ai; memset(&ai, 0, sizeof ai);
    if (!sceKernelGetAppInfo(ki->ki_pid, &ai) && !strcmp(ki->ki_comm, "eboot.bin") && strstr(ai.title_id, "38500")) { found = ki->ki_pid; break; } }
  free(buf); return found;
}
static intptr_t sym(pid_t pid, const char *lib, const char *name) {
  uint32_t h = 0; if (kernel_dynlib_handle(pid, lib, &h)) return 0; return kernel_dynlib_dlsym(pid, h, name);
}
#define BASE 0x400000
#define HOOK (BASE + 0x852213b)
static const uint8_t ORIG[5] = {0xe8, 0xd0, 0x70, 0xa4, 0x00};
static int write_code(pid_t pid, intptr_t addr, const void *buf, size_t len) {
  if (!kernel_proc_copyin(pid, buf, addr, len)) return 0;
  intptr_t pg = addr & ~0x3fffL; size_t n = ((addr + len + 0x3fff) & ~0x3fffL) - pg;
  int old = kernel_get_vmem_protection(pid, pg, n);
  if (kernel_mprotect(pid, pg, n, PROT_READ | PROT_WRITE | PROT_EXEC)) return -1;
  int rc = kernel_proc_copyin(pid, buf, addr, len);
  kernel_mprotect(pid, pg, n, old);
  return rc;
}

/* ---------------------------------------------------------------- descritores GFX10 */
static uint64_t g_va, g_game[2], g_gen;
                                   /* g_hdr: the game runs in HDR (screen format 24) */
static uint32_t g_disp_fmt = 56;   /* display buffers: 56 = 8_8_8_8 (SDR, the game's format 28); 50 = 2_10_10_10 (HDR, format 24) */   /* g_gen: 3rd display buffer (boot3) */
static uint64_t img_addr(int i) { return g_va + MP_OFF_IMAGES + MP_IMAGES[i].off; }
static void tdesc(uint32_t *d, uint64_t addr, uint32_t w, uint32_t h, uint32_t layers, uint32_t fmt, uint32_t sw) {
  d[0] = (uint32_t)(addr >> 8);
  d[1] = ((uint32_t)(addr >> 40) & 0xff) | (fmt << 20) | (((w - 1) & 3u) << 30);
  d[2] = ((w - 1) >> 2) | ((h - 1) << 14) | 0x80000000u;     /* HEIGHT at bit 14 (as in ps5vk) */
  d[3] = 0xfacu | (sw << 20) | ((layers > 1 ? 13u : 9u) << 28);
  d[4] = layers > 1 ? layers - 1 : 0; d[5] = 0x00400000u; d[6] = 0; d[7] = 0;   /* nivel unico */
}
static void image_desc(uint32_t *d, int img, int k) {
  if (img == MP_GAME_PREV || img == MP_GAME_CUR) {             /* the game's display buffer: 4K, R_X */
    uint64_t a = img == MP_GAME_PREV ? g_game[1 - k] : g_game[k];
    tdesc(d, a, 3840, 2160, 1, g_disp_fmt, 27);
  } else if (img == MP_IMG_OUT) {                                /* 3rd display buffer (ours) */
    tdesc(d, g_gen, 3840, 2160, 1, g_disp_fmt, 27);
  } else {
    const struct mp_image *im = &MP_IMAGES[img];
    /* HDR: our colour images hold what the display buffers hold, so they are 10 bits too (same size;
     * the descriptor format counts). Snapshots stay 8 bits: they are read on a PC. */
    uint32_t fmt = im->fmt;
    if (g_hdr && fmt == 56 && img != MP_IMG_SNAP0 && img != MP_IMG_SNAP1) fmt = g_disp_fmt;
    tdesc(d, img_addr(img), im->w, im->h, im->layers, fmt, 0);
  }
}
/* table of a pass: S = 0x60 (T# at +0, S# at +0x50), I = 0x20, B = 0x10 */
static uint32_t build_table(uint32_t *t, const struct mp_pass *p, int k) {
  uint32_t at = 0;
  for (int i = 0; i < p->nbind; i++) {
    uint32_t *d = t + at / 4;
    if (p->type[i] == 'S') {
      image_desc(d, p->img[i], k);
      d[20] = 0x92u; d[21] = 0x00fff000u; d[22] = 0x09500000u; d[23] = 0;      /* sampler linear, clamp */
      at += 0x60;
    } else if (p->type[i] == 'I') {
      image_desc(d, p->img[i], k); at += 0x20;
    } else {
      int ui = p->img[i] == MP_UI_BIND;
      uint64_t w = g_va + (ui ? MP_OFF_UI : MP_OFF_WEIGHTS);
      d[0] = (uint32_t)w; d[1] = (uint32_t)(w >> 32) & 0xffff; d[2] = ui ? 4096 + FONT_LEN : MP_WEIGHTS_BYTES; d[3] = 0x31016facu;
      at += 0x10;
    }
  }
  return at;
}
/* ---------------------------------------------------------------- PM4 */
static uint32_t *sh(uint32_t *at, uint32_t reg, int n, const uint32_t *v) {
  at[0] = 0xc0007600u | ((uint32_t)n << 16); at[1] = (reg - 0xb000u) / 4u;
  for (int i = 0; i < n; i++) at[2 + i] = v[i];
  return at + 2 + n;
}
/* waits for everything before to finish: RELEASE_MEM (flush) writes val, WAIT_REG_MEM waits for val.
 * The values go up along the list (0x1000, 0x1001...), so an old value never
 * satisfies the wait, not even from one frame to the next. (form already proven in gen60/interp) */
static uint32_t *barrier(uint32_t *at, uint64_t mk, uint32_t val) {
  at[0] = 0xc0000000u | (6u << 16) | (0x49u << 8); at[1] = (0x30cu << 12) | (5u << 8) | 20u;
  at[2] = 0x20000000u; at[3] = (uint32_t)mk; at[4] = (uint32_t)(mk >> 32); at[5] = val; at[6] = 0; at[7] = 0; at += 8;
  at[0] = 0xc0053c00u; at[1] = 3u | (1u << 4); at[2] = (uint32_t)mk; at[3] = (uint32_t)(mk >> 32); at[4] = val; at[5] = 0xffffffffu; at[6] = 4;
  return at + 7;
}
static uint32_t *g_push_at;   /* where the last pass's push constants were written */
static uint32_t *emit_pass(uint32_t *at, int pi, uint64_t table, uint64_t mk, uint32_t val) {
  const struct mp_pass *p = &MP_PASSES[pi];
  const struct mp_kernel *kk = &MP_KERNELS[p->k];
  uint64_t cva = g_va + MP_OFF_CODE + kk->off;
  uint32_t v[16];
  v[0] = 8; v[1] = 8; v[2] = kk->nz;                    at = sh(at, 0xb81c, 3, v);
  v[0] = (uint32_t)(cva >> 8); v[1] = (uint32_t)(cva >> 40); at = sh(at, 0xb830, 2, v);
  v[0] = kk->rsrc1; v[1] = kk->rsrc2;                  at = sh(at, 0xb848, 2, v);
  v[0] = 0; v[1] = 0; v[2] = (uint32_t)table;
  uint32_t n = 3;
  if (p->mode == 1) {                                             /* capture: push = address of the copy */
    int first = 0; while (MP_PASSES[first].mode != 1) first++;
    int which = pi == first ? 0 : 1;
    uint64_t a = img_addr(which ? MP_IMG_SNAP1 : MP_IMG_SNAP0);
    v[n++] = (uint32_t)a; v[n++] = (uint32_t)(a >> 32);
  } else {
    for (int i = 0; i < p->npush; i++) v[n++] = p->push[i];
  }
  g_push_at = at + 2 + 3;
  at = sh(at, 0xb900, (int)n, v);
  at[0] = 0xc0000000u | (3u << 16) | (0x15u << 8);
  at[1] = p->gx; at[2] = p->gy; at[3] = 1; at[4] = 0x1u | 0x40u | 0x8000u; at += 5;
  at[0] = 0xc0000000u | (0x46u << 8); at[1] = 0x407u; at += 2;
  return barrier(at, mk, val);
}
/* one frame's list: k = current buffer index; snapshot = capture passes instead of the copy */
static uint32_t g_ov_off[2][3], g_ov_solo[2], g_rc_off[2];
static uint32_t build_stream(uint32_t *w, int k, int foto, int solo) {
  int ovj = 0;
  uint64_t mk = g_va + MP_OFF_MARK;
  uint32_t *at = w, v[4];
  uint32_t val = 0x1000;
  at = barrier(at, mk, val++);                                     /* waits for the game's frame */
  v[0] = 0; v[1] = 0; v[2] = 0;                         at = sh(at, 0xb810, 3, v);
  v[0] = 0;                                             at = sh(at, 0xb854, 1, v);
  v[0] = 0;                                             at = sh(at, 0xb8a0, 1, v);
  v[0] = 0xffffffffu; v[1] = 0xffffffffu;               at = sh(at, 0xb858, 2, v);
  v[0] = 0; v[1] = 0;                                   at = sh(at, 0xb864, 2, v);
  v[0] = 0; v[1] = 0; v[2] = 0; v[3] = 0;               at = sh(at, 0xb890, 4, v);
#ifdef ORDER
  static const int order[] = {ORDER};
  for (unsigned oi = 0; oi < (foto ? sizeof order / sizeof order[0] : (unsigned)MP_NPASSES); oi++) {
    int i = foto ? order[oi] : (int)oi;
#else
  for (int i = 0; i < MP_NPASSES; i++) {
#endif
    const struct mp_pass *p = &MP_PASSES[i];
    if (solo != (p->mode == 4)) continue;     /* modo 4: lista "game only" (frame gen desligada) */
    if (p->mode == 1 && !foto) continue;
    if (p->mode == 2 && foto) continue;
#ifndef ORDER
    if (p->mode == 3) continue;
#endif
    uint64_t table = g_va + MP_OFF_TABLES + (uint64_t)k * 0x10000 + (uint64_t)i * 0x300;
    if (foto && i >= NPASS_FOTO && p->mode == 0) continue;
    if (!foto && p->mode == 3) continue;     /* debugging: only the first passes */
    at = emit_pass(at, i, table, mk, 0x1000 + 1 + (uint32_t)i);
    if (p->k == MP_OVERLAY_K && solo) g_ov_solo[k] = (uint32_t)(g_push_at - w);
    else if (p->k == MP_OVERLAY_K && !foto && ovj < 3) g_ov_off[k][ovj++] = (uint32_t)(g_push_at - w);
    if (p->k == MP_RCAS_K && !foto && !solo) g_rc_off[k] = (uint32_t)(g_push_at - w);
  }
  if (foto) {                                                      /* end signal for the injector */
    uint64_t m2 = mk + 64;
    at[0] = 0xc0000000u | (6u << 16) | (0x49u << 8); at[1] = (0x30cu << 12) | (5u << 8) | 20u;
    at[2] = 0x20000000u; at[3] = (uint32_t)m2; at[4] = (uint32_t)(m2 >> 32); at[5] = MH_DONE_VALUE; at[6] = 0; at[7] = 0; at += 8;
  }
  return (uint32_t)(at - w);
}
/* upload through the staging area: copyin into common memory, the routine in the game copies it to the GPU */
static uint64_t g_stg; static uint32_t g_seq;
static int lp_out_1440(void), lp_out_1080(void), lp_out_small(void);   /* (1440p/1080p) lsfg_build.h */
/* (0040) the routine has already stopped (stop request, game screen changed or memory returned): nothing goes to its va/stg any more,
 * which may already have been returned to the system and reused by the game */
static int fg_stopped(pid_t pid) {
  int32_t sr[2] = {0, 0}; uint32_t tr = 0;
  if (kernel_proc_copyout(pid, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, stage), sr, sizeof sr) ||
      kernel_proc_copyout(pid, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, disp_trip), &tr, 4)) return 1;
  return sr[0] == 9 || sr[1] || tr;
}
static int upload(pid_t pid, uint64_t va, const void *src, uint64_t len, FILE *f, const char *what) {
  uint64_t off = va - g_va, done = 0; int rc = 0;
  if (fg_stopped(pid)) { fprintf(f, "upload of %s cancelled: frame gen already stopped (0040)\n", what); return -1; }
  while (done < len && !rc) {
    uint64_t n = len - done < MH_STG_SIZE ? len - done : MH_STG_SIZE, n8 = (n + 7) & ~7ULL;
    if (kernel_proc_copyin(pid, (const uint8_t *)src + done, g_stg, n)) { rc = -1; break; }
    uint64_t req[2] = {off + done, n8}; uint32_t seq = ++g_seq;
    if (kernel_proc_copyin(pid, req, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, copy_off), 16) ||
        kernel_proc_copyin(pid, &seq, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, copy_seq), 4)) { rc = -1; break; }   /* game exiting: does not wait 2 s */
    int w = 0; uint32_t d = 0;
    for (; w < 1000; w++) { usleep(2000); kernel_proc_copyout(pid, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, copy_done), &d, 4); if (d == seq) break; }   /* (0027) 2 ms */
    if (d != seq) rc = -2;
    if (d != seq && lp_out_small()) {   /* (1440p, from thegl0w e1d36a8) no frame ran the copy in 2 s (the game froze): cancel the
                                        * request, otherwise a late copy would put the data of the NEXT upload at this address */
      uint32_t dn = 0; kernel_proc_copyout(pid, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, copy_done), &dn, 4);
      kernel_proc_copyin(pid, &dn, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, copy_seq), 4); g_seq = dn;
    }
    done += n;
  }
  fprintf(f, "upload %-8s %8lu bytes -> %#lx rc=%d\n", what, len, va, rc);
  return rc;
}
static void dump(pid_t pid, uint64_t va, uint64_t len, const char *path) {
  uint8_t *b = malloc(len); if (!b) return;
  if (!kernel_proc_copyout(pid, va, b, len)) { FILE *o = fopen(path, "wb"); if (o) { fwrite(b, 1, len, o); fclose(o); } }
  free(b);
}

#include "lsfg_build.h"
/* ---- menu v1.2: draws the panel (menu_draw.h) and sends only the rows that changed to the GPU. The image goes into the
 * frame gen's scratch memory (the frame gen is paused with the menu open); ovmenu.comp only blends it into the frame.
 * Order: on open, wait for the pause to take effect (150 ms) before writing; only then mark the image as ready (UI word 2).
 * On close, word 0 (menu visible) already turns off the pass in the same frame in which the frame gen comes back. */
static uint32_t g_ovbuf[MD_OW * MD_OH_MAX], g_ovprev[MD_OW * MD_OH_MAX];   /* (LILFORKgen) no third 7 MB buffer: the panel is drawn in g_ovbuf and moved down */
static int g_ovimg = -1, g_ov_was_open; static uint64_t g_ov_open_ms;
static int ov_find_img(void) {   /* the ovmenu pass: (target, UI = -11, menu image) */
  for (uint32_t i = 0; i < g_lp->npasses; i++) { const struct lp_pass *p = &g_lp->passes[i];
    if (p->nbind == 3 && p->ref[1] == -11 && p->type[2] == 'B' && p->ref[2] >= 0) return p->ref[2]; }
  return -1;
}
static void menu_present(pid_t pid, FILE *f, struct mh_state *s, uint64_t now_ms) {
  /* (30/11) applies to every pipe with the ovmenu pass (Lossless + Guard); the image has its own buffer */
  int img = (s->stage == 5 && s->pipe_kind >= 1 && s->pipe_kind <= LP_NPIPES && g_lp == LP_PIPES[s->pipe_kind - 1]) ? ov_find_img() : -1;
  int on = img >= 0;
  if (on != g_ovmenu || img != g_ovimg) { g_ovmenu = on; g_ovimg = img; g_ov_ready = 0; g_ov_was_open = 0; }
  if (!g_ovmenu) return;
  if (!g_menu_open) { if (g_ov_ready) g_ov_ready = 0; g_ov_was_open = 0; return; }
  if (!g_ov_was_open) { g_ov_was_open = 1; g_ov_open_ms = now_ms; memset(g_ovprev, 0xff, sizeof g_ovprev); g_ov_dirty = 1; }
  if (now_ms - g_ov_open_ms < 150 || !g_ov_dirty) return;
  g_ov_dirty = 0;
  struct md_view v; menu_view(&v);
  int h = md_render(g_ovbuf, MD_OW, MD_OH_MAX, &v);   /* rows from h down are empty */
  int off = (MD_OH_MAX - h) / 2; if (off < 0) off = 0;
  if (off) { memmove(g_ovbuf + (size_t)off * MD_OW, g_ovbuf, (size_t)(h + off <= MD_OH_MAX ? h : MD_OH_MAX - off) * MD_OW * 4);   /* centre it */
    memset(g_ovbuf, 0, (size_t)off * MD_OW * 4); }
  /* (0020) only the row ranges that changed (joining ranges less than 16 rows apart) */
  #define OV_ROWDIFF(y) memcmp(g_ovbuf + (size_t)(y) * MD_OW, g_ovprev + (size_t)(y) * MD_OW, MD_OW * 4)
  /* (0026) a change larger than one upload (page switch): the panel disappears while uploading and comes back whole */
  { size_t chg = 0; for (int y = 0; y < MD_OH_MAX; y++) if (OV_ROWDIFF(y)) chg += MD_OW * 4;
    if (g_ov_ready && chg > 3 * MH_STG_SIZE) { g_ov_ready = 0; ui_push(pid); } }   /* (0027) only the page switch (~7 MB) */
  for (int y0 = 0; y0 < MD_OH_MAX; y0++) {
    if (!OV_ROWDIFF(y0)) continue;
    int y1 = y0, gap = 0;
    for (int k = y0 + 1; k < MD_OH_MAX && gap < 16; k++) { if (OV_ROWDIFF(k)) { y1 = k; gap = 0; } else gap++; }
    size_t a = (size_t)y0 * MD_OW, n = (size_t)(y1 - y0 + 1) * MD_OW;
    if (upload(pid, lp_img_addr(g_ovimg) + a * 4, g_ovbuf + a, n * 4, f, "menu") == 0) memcpy(g_ovprev + a, g_ovbuf + a, n * 4);
    else g_ov_dirty = 1;
    y0 = y1;
  }
  #undef OV_ROWDIFF
  if (!g_ov_ready) { g_ov_ready = 1; ui_push(pid); }
}
/* FPS counter: measures over the last second and reads /data/lfg/config.txt (fps_na_tela=0|1) */
static uint64_t g_lc, g_lg, g_lt;
static uint64_t g_tr_bad;          /* (LILFORKgen) declared here: the FPS counter shows the late frames */
static uint64_t g_tr_bad_seen;     /* late frames already shown on the counter */
static uint64_t g_min_ticks, g_min_on;   /* (0019) per-frame minimum: value and what is on in the game */
static void ov_update(pid_t pid, struct mh_state *s) {
  struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
  uint64_t now = (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
  uint32_t on = (uint32_t)g_set.fps | (g_set.fps && g_hdr ? 2u : 0u);   /* (0019) bit 1: HDR, lower colours */
  if (g_lt && now > g_lt) {
    double dt = (now - g_lt) / 1e6;
    /* same order as the struct: ov_on, ov_real10, ov_tela10 */
#ifdef LPZ_STABLE
    /* (LILFORKgen) small number = late frames since the last read (~1 s): 0.0 = smooth. The game's FPS is always 30,
     * so its place shows what matters for stability. trip_sample counts every delivery that did not become 2 flips. */
    uint64_t late = g_tr_bad - g_tr_bad_seen; g_tr_bad_seen = g_tr_bad; if (late > 99) late = 99;
    uint32_t v[3] = {on, (uint32_t)(late * 10), (uint32_t)((s->calls - g_lc + s->gen_frames - g_lg) * 10.0 / dt + 0.5)};
#else
    uint32_t v[3] = {on, (uint32_t)((s->calls - g_lc) * 10.0 / dt + 0.5), (uint32_t)((s->calls - g_lc + s->gen_frames - g_lg) * 10.0 / dt + 0.5)};
#endif
    kernel_proc_copyin(pid, v, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, ov_on), sizeof v);
  }
  /* (0019) minimum only while the frame gen generates frames (loading, pause and frame gen off are left out) */
  { uint64_t want = s->gen_frames - g_lg >= 5 ? g_min_ticks : 0;
    if (want != g_min_on && !kernel_proc_copyin(pid, &want, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, min_ticks), 8)) g_min_on = want; }
  g_lc = s->calls; g_lg = s->gen_frames; g_lt = now;
}
/* pacing diagnostics: intervals between game deliveries and state of the display queue */
static double g_tsc_mhz;
static uint64_t rd_tsc(void) { uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((uint64_t)hi << 32) | lo; }
static void pace_report(FILE *f, struct mh_state *s) {
  if (!g_tsc_mhz) { uint64_t a = rd_tsc(); usleep(200000); g_tsc_mhz = (rd_tsc() - a) / 200000.0; }
  uint32_t n = s->ring_i < 32 ? s->ring_i : 32, i0 = s->ring_i - n;
  if (n < 3) return;
  char ln[1600]; int k = snprintf(ln, sizeof ln, "pacing (ms between deliveries):");
  for (uint32_t j = 1; j < n; j++) {
    uint32_t a = (i0 + j - 1) & 31, b = (i0 + j) & 31;
    k += snprintf(ln + k, sizeof ln - k, " %.1f", (s->ring[b].tsc - s->ring[a].tsc) / g_tsc_mhz / 1000.0);
  }
  fprintf(f, "%s\n", ln);
  k = snprintf(ln, sizeof ln, "queue: flips/delivery,pending,display:");
  for (uint32_t j = 1; j < n; j++) {
    uint32_t a = (i0 + j - 1) & 31, b = (i0 + j) & 31;
    k += snprintf(ln + k, sizeof ln - k, " %lu,%u,%u", s->ring[b].flips - s->ring[a].flips, s->ring[b].pending, s->ring[b].curbuf);
  }
  fprintf(f, "%s\n", ln);
  k = snprintf(ln, sizeof ln, "limiter fila_max=%d: wait_us,pending_after,gcq:", s->fila_max);
  for (uint32_t j = 1; j < n; j++) { uint32_t b = (i0 + j) & 31; k += snprintf(ln + k, sizeof ln - k, " %u,%u,%u", s->ring[b].wait_us, s->ring[b].pend_after, s->ring[b].gcq); }
  fprintf(f, "%s\n", ln);
  fprintf(f, "limiter: waits=%lu avg_us=%lu timeouts=%lu\n", s->lat_waits, s->lat_waits ? s->lat_wait_us / s->lat_waits : 0, s->lat_timeouts);
  k = snprintf(ln, sizeof ln, "ms between displayed flips:");
  for (uint32_t j = 1; j < n; j++) {
    uint32_t a = (i0 + j - 1) & 31, b = (i0 + j) & 31;
    if (s->ring[b].last_flip_tsc != s->ring[a].last_flip_tsc)
      k += snprintf(ln + k, sizeof ln - k, " %.1f", (s->ring[b].last_flip_tsc - s->ring[a].last_flip_tsc) / g_tsc_mhz / 1000.0);
  }
  fprintf(f, "%s\n", ln);
}
/* continuous late frame counter: a game delivery that did not become exactly 2 flips on screen (with the frame gen on,
 * each game frame = generated + real; 3 + 1 = one frame 50 ms and the next 16.7 ms). Report every 30 s. */
static uint32_t g_tr_last; static uint64_t g_tr_n;   /* g_tr_bad: further up */
/* detail of each late frame (to find the cause): up to 40 lines per 30 s report, in /data/lfg/tropecos.txt
 *   jogo_ms  = interval between this game delivery and the previous one (33.3 = normal; larger = the game itself was late)
 *   antes_ms = the interval of the previous delivery;  trocas = flips on screen between the two (2 = right)
 *   pend/pos = pending frames in the queue on arrival / after the limiter;  espera = us the limiter held
 *   gcq      = state of the game's command queue;  tela = buffer on screen */
static FILE *g_trf; static uint32_t g_trf_lines, g_dbl_last;
/* game time between deliveries, split by frame gen [0] off / [1] on: total, late (> 34.5 ms) and sum */
static uint64_t g_it_n[2], g_it_late[2]; static double g_it_sum[2], g_it_max[2];
static void trip_sample(struct mh_state *s) {
  if (s->ring_i < 3) { g_tr_last = s->ring_i; return; }
  if (!g_tsc_mhz) { uint64_t a0 = rd_tsc(); usleep(200000); g_tsc_mhz = (rd_tsc() - a0) / 200000.0; }
  uint32_t from = s->ring_i - g_tr_last > 30 ? s->ring_i - 30 : g_tr_last;
  int on = s->fg_on ? 1 : 0;
  for (uint32_t i = from + 1; i < s->ring_i; i++) {
    uint32_t a = (i - 1) & 31, b = i & 31, z = (i - 2) & 31;
    double ms = (s->ring[b].tsc - s->ring[a].tsc) / g_tsc_mhz / 1000.0;
    if (ms > 0 && ms < 200) { g_it_n[on]++; g_it_sum[on] += ms; if (ms > 34.5) g_it_late[on]++; if (ms > g_it_max[on]) g_it_max[on] = ms; }
    if (!on) continue;
    uint64_t d = s->ring[b].flips - s->ring[a].flips;
    g_tr_n++;
    if (d != 2) {
      g_tr_bad++;
      if (g_trf && g_trf_lines < 40) {
        g_trf_lines++;
        fprintf(g_trf, "game_ms=%.1f before_ms=%.1f flips=%lu pend=%u after=%u wait=%u gcq=%u display=%u\n",
                (s->ring[b].tsc - s->ring[a].tsc) / g_tsc_mhz / 1000.0, (s->ring[a].tsc - s->ring[z].tsc) / g_tsc_mhz / 1000.0,
                d, s->ring[b].pending, s->ring[b].pend_after, s->ring[b].wait_us, s->ring[b].gcq, s->ring[b].curbuf);
      }
    }
  }
  g_tr_last = s->ring_i - 1;
}
static void trip_report(FILE *f, int t, struct mh_state *s) {
  for (int k = 0; k < 2; k++) if (g_it_n[k]) {
    fprintf(f, "t=%d game frame time (frame gen %s): avg %.1f ms, max %.1f ms, late %.1f%% (%lu of %lu)\n", t, k ? "ON" : "off",
            g_it_sum[k] / g_it_n[k], g_it_max[k], 100.0 * g_it_late[k] / g_it_n[k], g_it_late[k], g_it_n[k]);
    g_it_n[k] = g_it_late[k] = 0; g_it_sum[k] = g_it_max[k] = 0;
  }
  if (!g_tr_n) return;
  fprintf(f, "t=%d stutters: %lu in %lu game frames (%.1f%%), fila_max=%d, extra frames: %u\n", t, g_tr_bad / 2, g_tr_n, 100.0 * g_tr_bad / 2 / g_tr_n, s->fila_max, s->dbl_frames - g_dbl_last);
  g_dbl_last = s->dbl_frames;
  if (!g_trf) g_trf = fopen("/data/lfg/tropecos.txt", "w");
  if (g_trf) { fprintf(g_trf, "--- t=%d: %lu of %lu deliveries not on 2 flips, fila_max=%d\n", t, g_tr_bad, g_tr_n, s->fila_max); fflush(g_trf); }
  g_trf_lines = 0;
  g_tr_n = g_tr_bad = 0;
}
/* (0039) the game's screen: buffers 0 and 1 of the table, format (24 HDR / 28 SDR), reset notice and state of the 3rd buffer routine */
struct disp_id { uint64_t b0, b1; uint32_t reset, cave; uint8_t fmt; };   /* (0040) reset: only byte 0xE3BDD40 (the game uses 0xE3BDD41/42 for other things) */
static int disp_read(pid_t pid, struct disp_id *d) {
  memset(d, 0, sizeof *d);
  return !kernel_proc_copyout(pid, BASE + 0xE3BEE20, &d->b0, 8) && !kernel_proc_copyout(pid, BASE + 0xE3BEE40, &d->b1, 8) &&
         !kernel_proc_copyout(pid, BASE + 0xE3BDD40, &d->reset, 1) && !kernel_proc_copyout(pid, BASE + 0xE7C6F80, &d->cave, 4) &&
         !kernel_proc_copyout(pid, MH_FMT_ADDR, &d->fmt, 1);
}
/* (0039) idea from gk-lzp-lsfg: at launch the game may switch SDR/HDR and rebuild the display buffers a few times. Only goes on
 * when it stayed the same for 8 s (buffers, format, no reset, 3rd buffer ready). After 2 min without settling it goes on as before */
static void disp_settle(pid_t pid, FILE *f) {
  struct disp_id a, b; int tries = 0; time_t t0 = time(NULL);
  while (time(NULL) - t0 < 120 && find_game() == pid) {
    int ok = disp_read(pid, &a) && a.b0 && a.b1 && !a.reset && a.cave == 2 && (a.fmt == 24 || a.fmt == 28);
    for (int i = 0; ok && i < 32; i++) { usleep(250000);
      ok = find_game() == pid && disp_read(pid, &b) && !memcmp(&a, &b, sizeof a); }
    tries++;
    if (ok) { fprintf(f, "game display stable: format %u (%s), 3rd buffer ready, %d attempt(s), %ld s\n", a.fmt,
                      a.fmt == 24 ? "HDR" : "SDR", tries, (long)(time(NULL) - t0)); return; }
    sleep(1);
  }
  disp_read(pid, &a);
  fprintf(f, "game display not stable after 2 min (format %u, reset %u, 3rd buffer %u): continuing anyway\n", a.fmt, a.reset, a.cave);
}
/* publishes the lists (slots) in the game state and turns on (stage 5) */
static struct disp_id g_disp0; static int g_disp0_ok;   /* (0040) the game screen read together with g_game */
static void pipe_publish(pid_t pid, struct mh_state *s) {
  if (fg_stopped(pid)) return;   /* (0040) does not turn on again (stage 5) a routine that has already stopped: it would return the memory again */
#define PUB(field) kernel_proc_copyin(pid, &s->field, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, field), sizeof s->field)
  PUB(slot_words); PUB(slot_ov); PUB(slot_rc); PUB(slot_cap); PUB(off_stream); PUB(off_ui); PUB(nvar); PUB(solo0); PUB(pipe_kind);
  s->dbl_pend_max = g_set.fila > 0 ? (uint32_t)g_set.fila : 4;   /* extra frame: only with the queue up to the normal level */
  PUB(off_dbl); PUB(dbl_words); PUB(dbl_ov); PUB(gen_idx2); PUB(dbl_ticks); PUB(dbl_pend_max); PUB(dbl_on);
  uint32_t z = 0; kernel_proc_copyin(pid, &z, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, hist), 4);
  apply_live(pid); ui_push(pid);
  { const struct disp_id *d = &g_disp0; if (g_disp0_ok && d->b0 && d->b1) {   /* (0039) the routine checks this every frame */
      /* (0040) the screen from when the game buffers were read (g_game), not the current one: if the game switched in between, the routine stops */
      s->disp_buf1 = d->b1; s->disp_reset = d->reset; s->disp_fmt = d->fmt; s->disp_buf0 = d->b0;
      PUB(disp_buf1); PUB(disp_reset); PUB(disp_fmt); PUB(disp_buf0); } }
  int32_t st = 5; kernel_proc_copyin(pid, &st, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, stage), 4);
#undef PUB
}
/* Lossless (LSFG) mode: code, constants, tables (k, h, pass), lists (k, h) + game only, font, black image */
static int ext_scan(pid_t pid, FILE *f);
static uint32_t g_ext_cnt[2];
static int g_vg_started, g_vg_early;   /* (0034) the frame gen has already turned on this session; held without the intro */
/* (0034) has the game really started? Reads 16 chunks of 256 bytes of the chosen depth, straight from memory (CPU, no
 * GPU), and counts words with content and the ones that changed since the previous read. On the loading screen the depth
 * stays empty/still; with the 3D scene it fills up and changes every frame. Returns how many chunks could be read. */
static int dp_probe(pid_t pid, int k, uint64_t a, uint32_t w, uint32_t h, uint32_t *nz, uint32_t *chg) {
  static uint32_t prv[2][16][64]; static uint64_t prv_a[2];
  uint32_t (*prev)[64] = prv[k];
  uint32_t cur[64]; int ok = 0; uint64_t sz = (uint64_t)w * h * 4;
  *nz = *chg = 0;
  if (!a || sz < 0x100000) return 0;
  if (prv_a[k] != a) { memset(prv[k], 0, sizeof prv[k]); prv_a[k] = a; }
  for (int i = 0; i < 16; i++) {
    uint64_t off = (sz / 18 * (uint64_t)(i + 1)) & ~255ULL;
    if (kernel_proc_copyout(pid, a + off, cur, sizeof cur)) continue;
    ok++;
    for (int j = 0; j < 64; j++) { if (cur[j]) (*nz)++; if (cur[j] != prev[i][j]) (*chg)++; prev[i][j] = cur[j]; }
  }
  return ok;
}
static int ext_ready(void) { return g_ext_addr[0] && g_ext_addr[1] && g_ext_cnt[0] >= 30 && g_ext_cnt[1] >= 60; }
static const char *g_why = "";   /* (0042) short reason for the stop notification */
/* (1440p, from thegl0w) maximum size of the vector/depth texture each pipe accepts (the vg_* index y * EW + x):
 * the 60% pipes (LH50, LG50, MG) up to 2304x1296, MG1440 up to the stock 2/3 scene of a 1440p output (2560x1440), the others 67% */
static void ext_max(const struct lp_pipe *p, uint32_t *w, uint32_t *h) {
  int p60 = p == &LH50 || p == &LG50 || p == &MG;
  *w = p == &MG1440 ? 2560u : p == &MG1080 ? 1920u : p60 ? 2304u : 2580u; *h = p == &MG1440 ? 1440u : p == &MG1080 ? 1080u : p60 ? 1296u : 1452u;
  if (p == &LG50 && lp_out_1440()) { *w = 2560u; *h = 1440u; } else if (p == &LG50 && lp_out_1080()) { *w = 1920u; *h = 1080u; }   /* (06/12) Lossless + Guard at the smaller output */   /* (1080p) the native scene up to 1920x1080 */
}
static int lsfg_upload(pid_t pid, FILE *f, struct mh_state *s) {
  g_va = s->va; g_lp = LP_PIPES[s->pipe_kind - 1];
  g_vg_hold = 0;
  if (g_lp->need_ext && !g_ext_addr[0] && !ext_scan(pid, f)) { fprintf(f, "game vectors: textures not found\n"); g_why = " - the game's images weren't found"; return 0; }
  if (g_lp->need_ext && !ext_ready()) {                 /* loading screen: the textures are still temporary */
    g_vg_hold = 1; fprintf(f, "game vectors: waiting for the game to load (vectors %u, depth %u references)\n", g_ext_cnt[0], g_ext_cnt[1]);
    /* (0042) no notification here: boot3 already said "60 FPS turns on by itself after loading" */
  } else if (g_lp->need_ext && !g_vg_started) {
    /* (0034) textures already ready at the first build: the game skipped the intro (VI-Patch "Skip intro logos") and is still
     * loading. Turning generation on at the 1st frame froze the GPU at the 2nd generated frame; holds a few seconds as on the
     * normal path (the same that runs after the intro) and only releases with stable textures in a new search. */
    g_vg_hold = 1; g_vg_early = 1; fprintf(f, "game vectors: ready at setup (intro skipped?): frame gen waits for the game to settle\n");
  }
  uint32_t emw, emh; ext_max(g_lp, &emw, &emh); if (emh != 1452u) emh += 16;   /* +16: the temporary loading screen texture at 60% (2304x1312, issue #11) */
  if (g_lp->need_ext && (!g_ext_addr[0] || !g_ext_addr[1] || g_ext_w[0] > emw || g_ext_h[0] > emh)) {
    fprintf(f, "game vectors: unexpected textures (%ux%u)\n", g_ext_w[0], g_ext_h[0]);
    g_why = " - this console or game version isn't supported (PS5 Pro and game 1.002.002 aren't)";   /* (0042) */
    /* (0048) safety for 0046: with VI-Patch's 1080p on, if the resolution still did not end up as ours, the notification says
     * what to do (before it said "PS5 Pro", and the player was on a base PS5) */
    if (vi_on("1080p")) { g_why = " - set 1080p=0 in /data/vi-patch/vipatch.txt and restart the game";   /* the file may be left over from an old VI-Patch */ fprintf(f, "  (VI-Patch 1080p is on: the notification asks to turn it off)\n"); }
    remove("/data/lfg/modo_em_teste");   /* refused on purpose: not a crash (the protection should not switch modes) */
    return 0; }
  /* (0019) new counter: the code goes into a free space of the allocation (after the font; else, the rest of the code area) */
  static uint32_t ovk[(sizeof OVK_CODE > sizeof OVK1440_CODE ? sizeof OVK_CODE : sizeof OVK1440_CODE) / 4];
  _Static_assert(sizeof OVK1080_CODE <= sizeof ovk, "OVK1080");
  const size_t ovk_len = OUT_SZ(OVK);   /* (1440p/1080p) */
  g_ovk = -1;
  for (uint32_t i = 0; i < g_lp->npasses; i++) if (lp_is_ov(&g_lp->passes[i])) { g_ovk = g_lp->passes[i].k; break; }
  if (g_ovk >= 0) {
    uint64_t a = (g_lp->off_ui + 4096 + FONT_LEN + 255) & ~255ULL, lim = g_lp->off_images;
    if (s->pipe_kind == 9 && lim > MH_OFF_DBL) lim = MH_OFF_DBL;                   /* MihawkGen: the double lists are there */
    if (a + ovk_len > lim) { a = ((uint64_t)g_lp->code_len + 255) & ~255ULL; lim = g_lp->off_tables; }
    if (a + ovk_len <= lim) {
      const uint32_t *oc = OVK_SEL(CODE); const uint16_t *oh = OVK_SEL(HI);
      unsigned nh = OUT_NHI(OVK);
      memcpy(ovk, oc, ovk_len);
      for (unsigned j = 0; j < nh; j++) ovk[oh[j]] = (ovk[oh[j]] & 0xffff0000u) | ((uint32_t)(g_va >> 32) & 0xffffu);
      g_ovk_off = a;
    } else g_ovk = -1;
  }
  fprintf(f, "FPS counter: %s\n", g_ovk >= 0 ? "new" : "the one in the pack (no room for the new one)");
  /* (0021) new Guard: right after the counter, in the same free space; only if the pass and the kernel match Guard v1.2.1 */
  /* (1440p) with the 1440p pipe the swapped Guard is the one compiled for 2560x1440 (GDK1440), never the 4K one */
  static uint32_t gdk[(sizeof GDK_CODE > sizeof GDK1440_CODE ? sizeof GDK_CODE : sizeof GDK1440_CODE) / 4];
  _Static_assert(sizeof GDK1080_CODE <= sizeof gdk, "GDK1080");
  const uint32_t *gdk_code = GDK_SEL(CODE); const uint16_t *gdk_hi = GDK_SEL(HI);
  const size_t gdk_len = OUT_SZ(GDK), gdk_nhi = OUT_NHI(GDK);
  g_gdk = -1;
  for (uint32_t i = 0; i < g_lp->npasses; i++) if (lp_is_guard(&g_lp->passes[i])) { g_gdk = g_lp->passes[i].k; break; }
  if (g_gdk >= 0 && (g_lp->kernels[g_gdk].npush != 2 || g_lp->kernels[g_gdk].scratch || ((g_lp->kernels[g_gdk].rsrc2 >> 1) & 31) != ((GDK_SEL(R2) >> 1) & 31))) g_gdk = -1;
  if (g_gdk >= 0 && g_ovk >= 0) {
    uint64_t a = (g_ovk_off + ovk_len + 255) & ~255ULL, lim = g_lp->off_images;
    if (s->pipe_kind == 9 && lim > MH_OFF_DBL) lim = MH_OFF_DBL;
    if (g_ovk_off < g_lp->off_tables) lim = g_lp->off_tables;                       /* the counter went into the rest of the code area */
    if (a + gdk_len <= lim) {
      memcpy(gdk, gdk_code, gdk_len);
      for (unsigned j = 0; j < gdk_nhi; j++) gdk[gdk_hi[j]] = (gdk[gdk_hi[j]] & 0xffff0000u) | ((uint32_t)(g_va >> 32) & 0xffffu);
      g_gdk_off = a;
    } else g_gdk = -1;
  } else g_gdk = -1;
  fprintf(f, "Guard: %s%s\n", g_gdk >= 0 ? "new (HUD that changes at 60 FPS)" : "the one in the pack", g_gdk >= 0 && GDK_IS1440() ? ", 1440p" : g_gdk >= 0 && GDK_IS1080() ? ", 1080p" : "");
  uint64_t tbl_bytes = 2ULL * LP_NVAR * g_lp->npasses * (uint64_t)g_lp->table_sz;
  uint8_t *code = malloc(g_lp->code_len), *tables = calloc(1, tbl_bytes), *streams = calloc(1, 8 * MH_STREAM_SLOT);
  if (!code || !tables || !streams) { free(code); free(tables); free(streams); return 0; }
  memcpy(code, g_lp->code, g_lp->code_len);
  uint32_t hi = (uint32_t)(g_va >> 32);
  for (unsigned j = 0; j < g_lp->nhipatch; j++) { uint32_t *w = (uint32_t *)code + g_lp->hipatch[j]; *w = (*w & 0xffff0000u) | (hi & 0xffffu); }
  for (int k = 0; k < 2; k++) for (int h = 0; h < LP_NVAR; h++) for (uint32_t p = 0; p < g_lp->npasses; p++)
    lp_build_table((uint32_t *)(tables + ((uint64_t)(k * LP_NVAR + h) * g_lp->npasses + p) * (uint64_t)g_lp->table_sz), &g_lp->passes[p], k);
  memset(s->slot_words, 0, sizeof s->slot_words); memset(s->slot_ov, 0, sizeof s->slot_ov); memset(s->slot_rc, 0, sizeof s->slot_rc);
  memset(s->slot_cap, 0, sizeof s->slot_cap);
  for (int k = 0; k < 2; k++) {
    uint32_t ovn;
    for (int h = 0; h < LP_NVAR; h++) {
      int slot = k * LP_NVAR + h;
      s->slot_words[slot] = lp_build_stream((uint32_t *)(streams + slot * MH_STREAM_SLOT), k, h, 0, s->slot_ov[slot], &ovn, s->slot_cap[slot]);
    }
    s->slot_words[6 + k] = lp_build_stream((uint32_t *)(streams + (6 + k) * MH_STREAM_SLOT), k, 0, 1, s->slot_ov[6 + k], &ovn, s->slot_cap[6 + k]);
  }
  s->off_stream = g_lp->off_stream; s->off_ui = g_lp->off_ui; s->nvar = LP_NVAR; s->solo0 = 6;
  fprintf(f, "LSFG lists: %u %u %u / %u %u %u  game only %u %u words (flow %dx%d)\n", s->slot_words[0], s->slot_words[1], s->slot_words[2],
          s->slot_words[3], s->slot_words[4], s->slot_words[5], s->slot_words[6], s->slot_words[7], g_lp->flow_w, g_lp->flow_h);
  int big = 0; for (int i = 0; i < 8; i++) if (s->slot_words[i] * 4 > MH_STREAM_SLOT) big = 1;
  static uint8_t zero[0x10000];
  int ok = !big &&
           upload(pid, g_va, code, g_lp->code_len, f, "code") == 0 &&
           (g_ovk < 0 || upload(pid, g_va + g_ovk_off, ovk, ovk_len, f, "counter") == 0) &&
           (g_gdk < 0 || upload(pid, g_va + g_gdk_off, gdk, gdk_len, f, "guard") == 0) &&
           upload(pid, g_va + g_lp->off_tables, tables, tbl_bytes, f, "tables") == 0 &&
           upload(pid, g_va + g_lp->off_mark, zero, 0x1000, f, "marks") == 0 &&
           upload(pid, g_va + g_lp->off_const, g_lp->consts, g_lp->consts_len, f, "consts") == 0 &&
           upload(pid, g_va + g_lp->off_stream, streams, 8 * MH_STREAM_SLOT, f, "lists") == 0 &&
           upload(pid, g_va + g_lp->off_ui + 4096, FONT, FONT_LEN, f, "font") == 0 &&
           upload(pid, lp_img_addr(g_lp->null_img), zero, 0x10000, f, "black") == 0 &&
           (!g_lp->init || upload(pid, lp_img_addr(g_lp->init_img), g_lp->init, g_lp->init_len, f, "weights") == 0);
  if (ok) { uint32_t a[4]; kernel_proc_copyout(pid, g_va, a, 16); ok = !memcmp(a, code, 16); fprintf(f, "check ok=%d\n", ok); }
  free(code); free(tables); free(streams);
  if (ok && s->pipe_kind == 9) lp_dbl_setup(pid, f, s);   /* extra frame (only with the 4th buffer) */
  if (ok) pipe_publish(pid, s);
  return ok;
}
static int pipe_upload(pid_t pid, FILE *f, struct mh_state *s) {
  g_vg_hold = 0;
  if (s->pipe_kind != 8 || !g_has_lsfg) {   /* (LILFORKgen) only Lossless + Guard; the MihawkGen weights are not even in the binary */
    fprintf(f, "mode %u refused: LILFORKgen only runs Lossless + Guard (pack %s)\n", s->pipe_kind, g_has_lsfg ? "ok" : "missing");
    return 0;
  }
  if (!lp_out_ok(s->pipe_kind)) {   /* (1440p) 1440p swapchain: only the matching pipes */
    fprintf(f, "mode %u has no pipe for output %ux%u: refused\n", s->pipe_kind, g_out_w, g_out_h);
    notify("LILFORKgen: at 1440p only MihawkGen + Guard runs - pick it in the menu"); return 0;
  }
  if (s->pipe_kind >= 1 && s->pipe_kind <= LP_NPIPES) return lsfg_upload(pid, f, s);
  int ok = 0;
  uint8_t *code = malloc(sizeof MP_CODE), *tables = calloc(1, 0x20000), *streams = calloc(1, 5 * MH_STREAM_SLOT);
  if (!code || !tables || !streams) { free(code); free(tables); free(streams); return 0; }
    g_va = s->va;
    memcpy(code, MP_CODE, sizeof MP_CODE);
    uint32_t hi = (uint32_t)(g_va >> 32);
    for (unsigned j = 0; j < sizeof MP_HIPATCH / 4; j++) { uint32_t *w = (uint32_t *)code + MP_HIPATCH[j]; *w = (*w & 0xffff0000u) | (hi & 0xffffu); }
    for (int k = 0; k < 2; k++)
      for (int p = 0; p < MP_NPASSES; p++) build_table((uint32_t *)(tables + k * 0x10000 + p * 0x300), &MP_PASSES[p], k);
    memset(s->slot_words, 0, sizeof s->slot_words); memset(s->slot_ov, 0, sizeof s->slot_ov); memset(s->slot_rc, 0, sizeof s->slot_rc);
    memset(s->slot_cap, 0, sizeof s->slot_cap);
    s->slot_words[0] = build_stream((uint32_t *)streams, 0, 0, 0);
    s->slot_words[1] = build_stream((uint32_t *)(streams + MH_STREAM_SLOT), 1, 0, 0);
    s->slot_words[2] = build_stream((uint32_t *)(streams + 2 * MH_STREAM_SLOT), 0, 1, 0);
    s->slot_words[3] = build_stream((uint32_t *)(streams + 3 * MH_STREAM_SLOT), 0, 0, 1);
    s->slot_words[4] = build_stream((uint32_t *)(streams + 4 * MH_STREAM_SLOT), 1, 0, 1);
    for (int k = 0; k < 2; k++) { s->slot_ov[k][0] = g_ov_off[k][0]; s->slot_ov[k][1] = g_ov_off[k][1]; s->slot_ov[k][2] = g_ov_off[k][2]; s->slot_ov[3 + k][0] = g_ov_solo[k]; s->slot_rc[k] = g_rc_off[k]; }
    s->off_stream = MP_OFF_STREAM; s->off_ui = MP_OFF_UI; s->nvar = 1; s->solo0 = 3; s->pipe_kind = 0;
    fprintf(f, "MihawkGen lists: k0=%u k1=%u photo=%u game only=%u/%u words\n", s->slot_words[0], s->slot_words[1], s->slot_words[2], s->slot_words[3], s->slot_words[4]);
    static uint8_t zero[0x1000];
    ok = upload(pid, g_va + MP_OFF_CODE, code, sizeof MP_CODE, f, "code") == 0 &&
         upload(pid, g_va + MP_OFF_TABLES, tables, 0x20000, f, "tables") == 0 &&
         upload(pid, g_va + MP_OFF_MARK, zero, sizeof zero, f, "marks") == 0 &&
         upload(pid, g_va + MP_OFF_STREAM, streams, 5 * MH_STREAM_SLOT, f, "lists") == 0 &&
         upload(pid, g_va + MP_OFF_UI + 4096, FONT, FONT_LEN, f, "font") == 0 &&
         upload(pid, g_va + MP_OFF_WEIGHTS, WEIGHTS, WEIGHTS_LEN, f, "weights") == 0;
    if (ok) {   /* checks a sample of each region */
      uint32_t a[4];
      kernel_proc_copyout(pid, g_va + MP_OFF_CODE, a, 16); ok &= !memcmp(a, code, 16);
      kernel_proc_copyout(pid, g_va + MP_OFF_WEIGHTS + WEIGHTS_LEN - 16, a, 16); ok &= !memcmp(a, WEIGHTS + WEIGHTS_LEN - 16, 16);
      fprintf(f, "check ok=%d\n", ok);
    }
    if (ok) {
      pipe_publish(pid, s);
    }
  free(code); free(tables); free(streams);
  return ok;
}
/* protection against a crash while building a mode: marker with the type; deleted after 15 s of generating frames */
#define MODE_GUARD "/data/lfg/modo_em_teste"
static int g_guard_msg = -2, g_guard_on, g_guard_t = -1; static uint64_t g_guard_frames;
static void guard_set(uint32_t kind) {
  FILE *gm = fopen(MODE_GUARD, "w"); if (gm) { fprintf(gm, "%u\n", kind); fclose(gm); }
  g_guard_on = 0; g_guard_t = -1;                        /* the main loop arms the count */
}
static uint32_t want_kind(void) { return 8u;   /* (LILFORKgen) only Lossless + Guard: MihawkGen is gone */
  if (!g_has_lsfg) return g_set.modo == 7 ? 9u : 0u;
  return g_set.modo == 7 ? 9u : g_set.modo == 6 ? 8u : g_set.modo == 5 ? 7u : g_set.modo == 4 ? 5u : g_set.modo == 3 ? 6u : g_set.modo == 2 ? 4u : g_set.modo == 1 ? 1u + (uint32_t)g_set.fluxo : 0u; }
static uint64_t kind_size(uint32_t kind) { return kind ? LP_PIPES[kind - 1]->total : MP_OFF_TOTAL; }
/* space left in the game's list each frame (skipped frames happen when it runs out) */
static int g_cb_logged;
static void space_report(FILE *f, struct mh_state *s) {
  fprintf(f, "list space (words): min=%u skipped=%lu margin=%u requests=%u ok=%u\n  per 1024 range:", s->sp_min, s->skip_space, s->margin, s->grow_calls, s->grow_ok);
  for (int i = 0; i < 16; i++) fprintf(f, " %u", s->sp_hist[i]);
  fprintf(f, "\n");
  if (s->cb_dumped && !g_cb_logged) {
    g_cb_logged = 1; fprintf(f, "list layout:");
    for (int i = 0; i < 16; i++) fprintf(f, " %#lx", s->cb_dump[i]);
    fprintf(f, "\n");
  }
}

/* searches the game memory for the descriptors (T#) of the motion vector (16_16_FLOAT) and
 * depth (32_FLOAT, Z layout) textures of screen size; keeps the most referenced of each */
static uint64_t g_dp_good;   /* depth that already showed content with the game running: LOCKED (never changes again) */
#define DP_KNOWN 0x105e820000ULL   /* the game's driving depth (same address in every session; the other is the menu one) */
/* (native 1440p, from thegl0w 928b7ba) the HUD layer at native 1440p (same address in sessions p27 and p29, like DP_KNOWN) */
#define HUD_KNOWN_NAT 0xfbe7460000ULL
/* (native 1440p, from thegl0w 643f57c) p27, p29 and p32 died with the GPU stuck in vg_ext, the 1st pass that reads the game's textures
 * through the descriptors found in the scan. At native there is no known depth address: an old descriptor whose
 * memory the game no longer maps brings the GPU down. Each chosen texture must be inside the game's mapped memory
 * (consecutive vmmap entries); one that is not is dropped (vectors/depth: the frame gen waits). */
static int vm_covers(pid_t pid, uint64_t a, uint64_t len) {   /* 1 covered, 0 not, -1 could not tell */
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_VMMAP, pid}; size_t sz = 0;
  if (sysctl(mib, 4, NULL, &sz, NULL, 0)) return -1;
  sz = sz * 4 / 3; char *map = malloc(sz); if (!map) return -1;
  if (sysctl(mib, 4, map, &sz, NULL, 0)) { free(map); return -1; }
  uint64_t end = a + len;
  for (int hop = 0; hop < 256 && a < end; hop++) {
    int adv = 0;
    for (char *p = map; p < map + sz;) {
      struct kinfo_vmentry *e = (struct kinfo_vmentry *)p; if (e->kve_structsize <= 0) break; p += e->kve_structsize;
      if (a >= e->kve_start && a < e->kve_end) { a = e->kve_end; adv = 1; break; }
    }
    if (!adv) break;
  }
  free(map); return a >= end;
}
static int ext_mapped(pid_t pid, FILE *f, int e) {
  if (!g_ext_addr[e]) return 1;
  uint64_t bpp = (e >= 2 && e <= 5 && g_ext_fmt[e] == 71) ? 8 : 4, len = ((uint64_t)g_ext_w[e] * g_ext_h[e] * bpp + 0xffff) & ~0xffffULL;
  int r = vm_covers(pid, g_ext_addr[e], len), rm = 1;
  uint64_t meta = (uint64_t)(g_ext_desc[e][7] & 0x00ffffffu) << 16;   /* compression metadata (descriptor word 7) */
  if (meta) rm = vm_covers(pid, meta, 0x10000);
  if (rm == 0) fprintf(f, "  texture %d %#lx: metadata %#lx outside mapped memory (warning only)\n", e, g_ext_addr[e], meta);
  if (r == 0) { fprintf(f, "  texture %d %#lx (%ux%u) outside the game mapped memory: dropped\n", e, g_ext_addr[e], g_ext_w[e], g_ext_h[e]); return 0; }
  return 1;
}
struct ext_c { uint64_t base; uint32_t fmt, sw, w, h, n, d[8]; };
static int ext_scan(pid_t pid, FILE *f) {
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_VMMAP, pid}; size_t sz = 0;
  if (sysctl(mib, 4, NULL, &sz, NULL, 0)) return 0;
  sz = sz * 4 / 3; char *map = malloc(sz);
  if (!map || sysctl(mib, 4, map, &sz, NULL, 0)) { free(map); return 0; }
  static struct ext_c c[256]; int nc = 0;
  static struct { uint64_t base; uint32_t fmt, sw, w, h, w6, w7, n; } x[768]; int nx = 0;   /* diagnostics: everything at render size */
  const uint32_t CH = 1 << 20; uint8_t *buf = malloc(CH);
  time_t t0 = time(NULL); uint64_t total = 0;
  for (char *p = map; buf && p < map + sz;) {
    struct kinfo_vmentry *e = (struct kinfo_vmentry *)p;
    if (e->kve_structsize <= 0) break;
    p += e->kve_structsize;
    uint64_t len = e->kve_end - e->kve_start;
    if (!(e->kve_protection & 1) || len > (2ULL << 30) || e->kve_start < 0x1000000000ULL || e->kve_start >= 0x1100000000ULL) continue;
    for (uint64_t off = 0; off < len; off += CH) {
      uint32_t n = len - off < CH ? (uint32_t)(len - off) : CH;
      if (kernel_proc_copyout(pid, e->kve_start + off, buf, n)) break;
      total += n;
      const uint32_t *wv = (const uint32_t *)buf;
      for (uint32_t i = 0; i + 8 <= n / 4; i++) {
        uint32_t w1 = wv[i + 1], w2 = wv[i + 2], w3 = wv[i + 3];
        if ((w3 >> 28) != 9) continue;
        uint32_t fmt = (w1 >> 20) & 0x1ff, sw = (w3 >> 20) & 0x1f;
        { uint32_t xw = ((w2 & 0x3fff) << 2 | w1 >> 30) + 1, xh = ((w2 >> 14) & 0x3fff) + 1;
          if (xw >= 1900 && xw <= 2400 && xh >= 1060 && xh <= 1320) {
            uint64_t xb = ((uint64_t)wv[i] << 8) | ((uint64_t)(w1 & 0xff) << 40); uint32_t x6 = wv[i + 6] & 0x00ff0000u; int j;
            for (j = 0; j < nx; j++) if (x[j].base == xb && x[j].fmt == fmt && x[j].w6 == x6) { x[j].n++; break; }
            if (j == nx && nx < 768) { x[nx].base = xb; x[nx].fmt = fmt; x[nx].sw = sw; x[nx].w = xw; x[nx].h = xh; x[nx].w6 = x6; x[nx].w7 = wv[i + 7]; x[nx].n = 1; nx++; }
          } }
        int col4k = (fmt == 56 || fmt == 50 || fmt == 36 || fmt == 71) && sw == 27;
        if (!((fmt == 29 && sw == 27) || (fmt == 22 && sw == 24) || col4k)) continue;
        uint32_t w = ((w2 & 0x3fff) << 2 | w1 >> 30) + 1, h = ((w2 >> 14) & 0x3fff) + 1;
        if (w < 1280 || h < 720 || w > 3840 || h > 2160 || (long)w * 9 - (long)h * 16 > (long)w / 8 || (long)h * 16 - (long)w * 9 > (long)w / 8) continue;
        uint64_t base = ((uint64_t)wv[i] << 8) | ((uint64_t)(w1 & 0xff) << 40);
        /* (0056, from thegl0w, true-1440p fork b5834ca) words 6-7 must look like a descriptor: word 6 only bits 16-23
         * (0x7b0000 / 0x6b0000 / 0x280000), word 7 zero or the compression metadata right after the texture (up to 256 MB).
         * An 8-word copy with garbage after the first 6 and bit 20 set replaced the right one (HDR rule below) and
         * the GPU read metadata from a wrong address. In the reports: 10 of 113 sessions picked one of these (little squares, #79) */
        { uint32_t w6 = wv[i + 6], w7 = wv[i + 7]; uint64_t meta = (uint64_t)(w7 & 0x00ffffffu) << 16;
          if ((w6 & 0xff00ffffu) || (w7 && ((w7 & 0xff000000u) || meta <= base || meta - base > 0x10000000ULL))) continue; }
        int j; for (j = 0; j < nc; j++) if (c[j].base == base && c[j].fmt == fmt) { c[j].n++;
          /* (30/11, HDR) the same texture shows up with 2 descriptors (word 6 = 0x7b0000 and 0x6b0000). In SDR the 1st found was
           * 0x7b and the vectors came out right; in HDR the 1st is 0x6b and they came with garbage. The one with bit 20 is kept. */
          if ((wv[i + 6] & 0x00100000u) && !(c[j].d[6] & 0x00100000u)) for (int q = 0; q < 8; q++) c[j].d[q] = wv[i + q];
          break; }
        if (j == nc && nc < 256) { c[nc] = (struct ext_c){base, fmt, sw, w, h, 1, {0}}; for (int q = 0; q < 8; q++) c[nc].d[q] = wv[i + q]; nc++; }
      }
    }
    if (time(NULL) - t0 > 60) break;
  }
  free(buf); free(map);
  if (!access("/data/lfg/diag_texturas", F_OK)) {   /* diagnostics: full list (in HDR the vectors arrive with garbage) */
    for (int j = 0; j < nx; j++) if (x[j].n >= 3) fprintf(f, "  tex base=%#lx fmt=%u sw=%u %ux%u w6=%#x meta=%#x times=%u\n", x[j].base, x[j].fmt, x[j].sw, x[j].w, x[j].h, x[j].w6, x[j].w7, x[j].n);
    fprintf(f, "  (textures at render size: %d variants)\n", nx);
  }
  int best[2] = {-1, -1};
  for (int j = 0; j < nc; j++) {   /* sticky choice: the texture in use stays if it still exists (>= 20 references) */
    int e = c[j].fmt == 29 ? 0 : 1;
    if (g_ext_addr[e] && c[j].base == g_ext_addr[e] && c[j].n >= 20) best[e] = -2 - j;
    if (c[j].n >= 3) fprintf(f, "  candidate %s base=%#lx %ux%u sw=%u times=%u\n", e ? "depth" : "vectors", c[j].base, c[j].w, c[j].h, c[j].sw, c[j].n);
    if (e == 0 && best[0] > -2 && (best[0] < 0 || c[j].n > c[best[0]].n)) best[0] = j;
  }
  if (best[0] <= -2) best[0] = -2 - best[0];
  int stick1 = -1; for (int j = 0; j < nc; j++) if (c[j].fmt == 22 && g_ext_addr[1] && c[j].base == g_ext_addr[1] && c[j].n >= 20) stick1 = j;
  for (int j = 0; j < nc; j++) if (c[j].fmt == 22 && best[0] >= 0 && c[j].w == c[best[0]].w && c[j].h == c[best[0]].h)
    if (best[1] < 0 || c[j].n > c[best[1]].n) best[1] = j;
  if (stick1 >= 0 && best[0] >= 0 && c[stick1].w == c[best[0]].w && c[stick1].h == c[best[0]].h) best[1] = stick1;
  for (int j = 0; j < nc; j++) if (c[j].fmt == 22 && c[j].base == DP_KNOWN && c[j].n >= 3 && best[0] >= 0 && c[j].w == c[best[0]].w && c[j].h == c[best[0]].h) best[1] = j;   /* the known one first */
  for (int j = 0; j < nc; j++) if (g_dp_good && c[j].fmt == 22 && c[j].base == g_dp_good && c[j].n >= 3 && best[0] >= 0 && c[j].w == c[best[0]].w && c[j].h == c[best[0]].h) best[1] = j;
  int alt = -1;   /* the other candidate (the GPU counts the content of both; the injector keeps the one that has it) */
  for (int j = 0; j < nc; j++) if (c[j].fmt == 22 && best[1] >= 0 && j != best[1] && c[j].base != c[best[1]].base && c[j].n >= 20 && c[j].w == c[best[1]].w && c[j].h == c[best[1]].h)
    if (alt < 0 || c[j].n > c[alt].n) alt = j;
  g_ext_cnt[0] = best[0] >= 0 ? c[best[0]].n : 0; g_ext_cnt[1] = best[1] >= 0 ? c[best[1]].n : 0;
  /* candidates for the scene without HUD: 4K colour textures (except the display buffers), the 4 most referenced */
  uint64_t hud_prev = g_ext_addr[2];   /* (0027) the HUD layer already chosen stays, if it is still among the candidates */
  for (int e = 2; e < 6; e++) g_ext_addr[e] = 0;
  /* (1440p, from thegl0w) at native the post/UI and the HUD layer are the output size (2560x1440); without native, 4K */
  const uint32_t hw = g_native ? g_out_w : 3840u, hh = g_native ? g_out_h : 2160u;
  for (int e = 2; e < 6; e++) {
    int bj = -1;
    if (e == 2 && g_native) {   /* (928b7ba) in the game the 2560x1440 textures of the scene itself (G-buffer) have more references than the
                                 * HUD layer: the most referenced became the scene and the HUD warped (p29). The known address
                                 * stays, else the previous choice while it exists */
      int prev = -1;
      for (int j = 0; j < nc; j++) {
        if (c[j].fmt != 56 || c[j].w != hw || c[j].h != hh) continue;
        if (c[j].base == HUD_KNOWN_NAT) { bj = j; break; }
        if (hud_prev && c[j].base == hud_prev && c[j].n >= 3) prev = j;
      }
      if (bj < 0) bj = prev;
      if (bj >= 0) fprintf(f, "  HUD layer (native 1440p): %#lx %s\n", c[bj].base, c[bj].base == HUD_KNOWN_NAT ? "(known address)" : "(same as before)");
    }
    if (bj < 0)
    for (int j = 0; j < nc; j++) {
      if (!(c[j].fmt == 56 || (e > 2 && (c[j].fmt == 50 || c[j].fmt == 36 || c[j].fmt == 71))) || c[j].w != hw || c[j].h != hh) continue;   /* the 1st (HUD layer) is RGBA8 */
      if (c[j].base == g_game[0] || c[j].base == g_game[1] || c[j].base == g_gen) continue;
      int used = 0; for (int q = 2; q < e; q++) if (g_ext_addr[q] == c[j].base) used = 1;
      if (!used && (bj < 0 || c[j].n > c[bj].n)) bj = j;
      if (e == 2 && hud_prev && c[j].base == hud_prev && c[j].fmt == 56) { bj = j; break; }   /* (0027) on the map the most used one is the map's */
    }
    if (bj < 0) break;
    g_ext_addr[e] = c[bj].base; g_ext_w[e] = c[bj].w; g_ext_h[e] = c[bj].h; g_ext_sw[e] = c[bj].sw; g_ext_fmt[e] = c[bj].fmt; g_ext_n[e] = c[bj].n;
    for (int q = 0; q < 8; q++) g_ext_desc[e][q] = c[bj].d[q];
    fprintf(f, "  scene without HUD? candidate %d: %#lx format %u times %u\n", e - 2, c[bj].base, c[bj].fmt, c[bj].n);
  }
  fprintf(f, "scan: %.0f MiB in %ld s\n", total / 1048576.0, (long)(time(NULL) - t0));
  for (int e = 0; e < 2; e++) if (best[e] >= 0) {
    g_ext_addr[e] = c[best[e]].base; g_ext_w[e] = c[best[e]].w; g_ext_h[e] = c[best[e]].h; g_ext_sw[e] = c[best[e]].sw;
    for (int q = 0; q < 8; q++) g_ext_desc[e][q] = c[best[e]].d[q];
    fprintf(f, "  descriptor:"); for (int q = 0; q < 8; q++) fprintf(f, " %08x", g_ext_desc[e][q]); fprintf(f, "\n");
    if (e == 0) {   /* HDR diagnostics: the same vector texture read in 2 other ways (only for capture) */
      for (int v = 7; v <= 8; v++) { g_ext_addr[v] = g_ext_addr[0]; g_ext_w[v] = g_ext_w[0]; g_ext_h[v] = g_ext_h[0]; g_ext_sw[v] = g_ext_sw[0]; memcpy(g_ext_desc[v], g_ext_desc[0], sizeof g_ext_desc[0]); }
      g_ext_desc[7][6] &= 0x000fffffu; g_ext_desc[7][7] = 0;     /* 7: RAW - no compression (bits 20-23 and metadata address zeroed) */
      g_ext_desc[8][6] &= ~0x00100000u;                          /* 8: with compression, without bit 20 (the 0x6b descriptor) */
    }
    fprintf(f, "chosen %s: %#lx %ux%u\n", e ? "depth" : "vectors", g_ext_addr[e], g_ext_w[e], g_ext_h[e]);
  }
  g_ext_addr[6] = 0;
  if (alt >= 0) { g_ext_addr[6] = c[alt].base; g_ext_w[6] = c[alt].w; g_ext_h[6] = c[alt].h; g_ext_sw[6] = c[alt].sw; for (int q = 0; q < 8; q++) g_ext_desc[6][q] = c[alt].d[q];
                  fprintf(f, "  other depth candidate: %#lx\n", g_ext_addr[6]); }
  if (g_native) {   /* (643f57c) calibration: the game's own display buffer must show up as mapped, otherwise vmmap does not list GPU memory */
    int cal = g_game[0] ? vm_covers(pid, g_game[0], (uint64_t)g_out_w * g_out_h * 4) : -1, bad = 0;
    if (cal != 1) fprintf(f, "  memory check: display buffer %#lx is not in the map (%d): check turned off\n", g_game[0], cal);
    else {
      for (int e = 0; e <= 6; e++) if (!ext_mapped(pid, f, e)) { g_ext_addr[e] = 0; if (!e) g_ext_addr[7] = g_ext_addr[8] = 0; if (e < 2) { g_ext_cnt[e] = 0; best[e] = -1; } bad++; }
      fprintf(f, "  textures checked against mapped memory: %s\n", bad ? "some dropped" : "all ok");
    }
  }
  return best[0] >= 0 || best[1] >= 0;
}
/* rebuilds the descriptor tables and the lists (after finding the game textures) */
static int lsfg_rebuild(pid_t pid, FILE *f, struct mh_state *s) {
  uint64_t tbl_bytes = 2ULL * LP_NVAR * g_lp->npasses * (uint64_t)g_lp->table_sz;
  uint8_t *tables = calloc(1, tbl_bytes), *streams = calloc(1, 8 * MH_STREAM_SLOT);
  if (!tables || !streams) { free(tables); free(streams); return 0; }
  for (int k = 0; k < 2; k++) for (int h = 0; h < LP_NVAR; h++) for (uint32_t p = 0; p < g_lp->npasses; p++)
    lp_build_table((uint32_t *)(tables + ((uint64_t)(k * LP_NVAR + h) * g_lp->npasses + p) * (uint64_t)g_lp->table_sz), &g_lp->passes[p], k);
  /* (1440p, from thegl0w e1d36a8) frame gen on: the tables and lists were rewritten in place while the GPU could be running them.
   * At native the HUD candidates change on almost every search (p29 t=120: GPU stopped in vg_ext right after the tables, the game
   * closed). Pause first: the "game only" list does not use these descriptors; after 3 of them, no normal list is
   * running. An upload that fails leaves the frame gen paused (g_rb_hold) and the loop tries again; it only comes back with a complete one. */
  if (lp_out_small() && s->stage == 5) {
    int32_t z = 0; uint32_t s0 = 0, s1 = 0; int i;
    kernel_proc_copyin(pid, &z, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, fg_on), 4); g_rb_hold = 1;
    kernel_proc_copyout(pid, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, solo_frames), &s0, 4);
    for (i = 0; i < 50; i++) { usleep(10000); kernel_proc_copyout(pid, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, solo_frames), &s1, 4); if (s1 - s0 >= 3) break; }
    usleep(20000);
    fprintf(f, "  rebuild: frame gen paused (%u game-only frames in %d0 ms)\n", s1 - s0, i + 1);
  }
  if (g_native && (!g_ext_addr[0] || !g_ext_addr[1])) {   /* (643f57c) vectors or depth dropped (outside the map): nothing to run */
    if (s->stage == 5) g_rb_hold = 1;
    fprintf(f, "  rebuild: no valid vectors or depth, frame gen stays paused (new search in 5 s)\n");
    free(tables); free(streams); return 0;
  }
  int ok = upload(pid, g_va + g_lp->off_tables, tables, tbl_bytes, f, "tables") == 0;
  if (ok && g_lp->need_ext) {                            /* the game texture size goes into the lists (push) */
    for (int k = 0; k < 2; k++) {
      uint32_t ovn;
      for (int h = 0; h < LP_NVAR; h++) { int slot = k * LP_NVAR + h;
        s->slot_words[slot] = lp_build_stream((uint32_t *)(streams + slot * MH_STREAM_SLOT), k, h, 0, s->slot_ov[slot], &ovn, s->slot_cap[slot]); }
      s->slot_words[6 + k] = lp_build_stream((uint32_t *)(streams + (6 + k) * MH_STREAM_SLOT), k, 0, 1, s->slot_ov[6 + k], &ovn, s->slot_cap[6 + k]);
    }
    ok = upload(pid, g_va + g_lp->off_stream, streams, 8 * MH_STREAM_SLOT, f, "lists") == 0;
    if (ok && s->pipe_kind == 9) lp_dbl_setup(pid, f, s);
    if (ok) pipe_publish(pid, s);
  }
  free(tables); free(streams);
  if (g_rb_hold) {
    if (ok) { g_rb_hold = 0; apply_live(pid); }   /* complete: the frame gen comes back as the menu says */
    else fprintf(f, "  rebuild failed: frame gen stays paused, retry in 5 s\n");
  }
  return ok;
}
/* (LILFORKgen) the capture and 60 s recording debug tools (/data/lfg/capturar, /data/lfg/gravar) are removed */
/* GPU time of our list (GPU clock written at the start, before the assembly and at the end) */
static uint64_t g_ts_last0, g_ts_n, g_ts_sum, g_ts_max, g_ts_cmp_sum, g_ts_per_sum, g_ts_per_n;
static uint64_t g_prof_sum[24], g_prof_cnt[24];
static void gpu_time_sample(pid_t pid, struct mh_state *s) {
  uint64_t v[3]; if (kernel_proc_copyout(pid, s->va + g_lp->off_mark + 0x200, v, sizeof v)) return;
  if (!v[0] || v[0] == g_ts_last0 || v[2] < v[0] || v[2] - v[0] > 100000000ULL) return;
  if (g_ts_last0 && v[0] > g_ts_last0 && v[0] - g_ts_last0 < 10000000ULL) { g_ts_per_sum += v[0] - g_ts_last0; g_ts_per_n++; }
  g_ts_last0 = v[0];
  uint64_t d = v[2] - v[0]; g_ts_n++; g_ts_sum += d; if (d > g_ts_max) g_ts_max = d;
  if (v[1] > v[0] && v[1] < v[2]) g_ts_cmp_sum += v[2] - v[1];
  /* per-pass profile (30/11): marks at mk + 0x300; duration = until the next mark of this frame (or the end of the list) */
  uint64_t pt[24];
  if (g_prof_n > 0 && !kernel_proc_copyout(pid, s->va + g_lp->off_mark + 0x300, pt, sizeof pt)) {
    for (int a = 0; a < g_prof_n; a++) {
      if (pt[a] < v[0] || pt[a] > v[2]) continue;           /* mark from another frame (pass that did not run in this one) */
      uint64_t nx = v[2];
      for (int b = 0; b < g_prof_n; b++) if (b != a && pt[b] > pt[a] && pt[b] <= v[2] && pt[b] < nx) nx = pt[b];
      g_prof_sum[a] += nx - pt[a]; g_prof_cnt[a]++;
    }
  }
}
static void gpu_time_report(FILE *f) {
  if (!g_ts_n) return;
  /* clock: assumes 100 MHz; checked against the interval between frames (should be ~33.3 ms) */
  double per = g_ts_per_n ? (double)g_ts_per_sum / g_ts_per_n / 100000.0 : 0;
  fprintf(f, "GPU our list: avg %.2f ms, max %.2f ms, vector part (+counter) %.2f ms (%lu frames; frame interval %.1f ms at 100 MHz)\n",
          g_ts_sum / (double)g_ts_n / 100000.0, g_ts_max / 100000.0, g_ts_cmp_sum / (double)g_ts_n / 100000.0, g_ts_n, per);
  fprintf(f, "profile (pass:groups=ms):");
  for (int a = 0; a < g_prof_n; a++) {
    const struct lp_pass *p = &g_lp->passes[g_prof_pass[a]];
    if (g_prof_cnt[a] && (uint32_t)g_prof_pass[a] < g_lp->npasses) fprintf(f, " %d:k%d:%ux%u=%.2f", g_prof_pass[a], p->k, p->gx, p->gy, g_prof_sum[a] / (double)g_prof_cnt[a] / 100000.0);
    g_prof_sum[a] = g_prof_cnt[a] = 0;
  }
  fputc(10, f);
  g_ts_n = g_ts_sum = g_ts_max = g_ts_cmp_sum = g_ts_per_sum = g_ts_per_n = 0;
}
/* v1.2: during play, checks what the frame gen needs (motion blur off, internal resolution, up to 60%).
 * If another payload changed it (e.g. an unlocker that reapplies its own), restores it with the game frozen for a moment and notifies
 * once. Unknown bytes stay as they are (boot3 already notified at launch). */
static int g_enf_warned;
static void enforce_needs(pid_t pid, FILE *f, uint64_t calls) {
  /* safety: only with the game alive and delivering frames (closing, frozen or loading: not touched) */
  static uint64_t last_calls;
  int alive = calls != last_calls; last_calls = calls;
  if (!alive || find_game() != pid) return;
  static const uint32_t MB_RVA[2] = {0x4067792u, 0x64bbf36u};
  static const uint8_t MB_ORIG[6] = {0x8a, 0x80, 0x28, 0x05, 0x00, 0x00}, MB_PATCH[6] = {0x30, 0xc0, 0x90, 0x90, 0x90, 0x90};
  static const uint8_t RES_ORIG[18] = {0xc4, 0xe2, 0x79, 0x18, 0x05, 0x23, 0x0c, 0x99, 0x03, 0xc5, 0xf8, 0x13, 0x87, 0x90, 0x00, 0x00, 0x00, 0xc3};
  static const uint8_t RES_TAIL[13] = {0x89, 0x87, 0x90, 0x00, 0x00, 0x00, 0x89, 0x87, 0x94, 0x00, 0x00, 0x00, 0xc3};
  float fv = RES_VAL[g_res_boot] / 100.0f;
  uint8_t want[18]; want[0] = 0xb8; memcpy(want + 1, &fv, 4); memcpy(want + 5, RES_TAIL, 13);
  /* (1440p/1080p) the scale boot3 used: native = res1440n_pct (always written); 1440p output without native = res_1440 below
   * 2/3, else the game's (67 = original, never above: 0.67 crashed) */
  if (lp_out_1080() && g_native) { fv = res1080n_pct() / 100.0f; memcpy(want + 1, &fv, 4); }   /* (1080p) the same calculation as boot3 */
  else if (lp_out_1440() && g_native) { fv = res1440n_pct() / 100.0f; memcpy(want + 1, &fv, 4); }
  else if (lp_out_1440()) { if (res1440_pct() >= 67) memcpy(want, RES_ORIG, 18); else { fv = res1440_pct() / 100.0f; memcpy(want + 1, &fv, 4); } }
  uint8_t cur[18]; int fix_mb[2] = {0, 0}, fix_res = 0;
  for (int i = 0; i < 2; i++) if (!kernel_proc_copyout(pid, BASE + MB_RVA[i], cur, 6) && !memcmp(cur, MB_ORIG, 6)) fix_mb[i] = 1;
  if (!kernel_proc_copyout(pid, BASE + 0x62eadc0u, cur, 18) && memcmp(cur, want, 18) &&
      (!memcmp(cur, RES_ORIG, 18) || (cur[0] == 0xb8 && !memcmp(cur + 5, RES_TAIL, 13)))) fix_res = 1;
  if (!fix_mb[0] && !fix_mb[1] && !fix_res) return;
  if (g_game_paused) return;   /* (0008) game suspended: not touched */
  int frozen = !kill(pid, SIGSTOP); g_self_stop = frozen;   /* (0008) the freeze is ours: the copies go on */
  if (!frozen || find_game() != pid) { if (frozen) kill(pid, SIGCONT); g_self_stop = 0; return; }   /* did not freeze or the game is exiting: give up */
  /* with the game stopped, check again: only write if the bytes are still the expected ones */
  for (int i = 0; i < 2; i++) if (fix_mb[i] && (kernel_proc_copyout(pid, BASE + MB_RVA[i], cur, 6) || memcmp(cur, MB_ORIG, 6))) fix_mb[i] = 0;
  if (fix_res && (kernel_proc_copyout(pid, BASE + 0x62eadc0u, cur, 18) || !(!memcmp(cur, RES_ORIG, 18) || (cur[0] == 0xb8 && !memcmp(cur + 5, RES_TAIL, 13))))) fix_res = 0;
  for (int i = 0; i < 2; i++) if (fix_mb[i]) write_code(pid, BASE + MB_RVA[i], MB_PATCH, 6);
  if (fix_res) write_code(pid, BASE + 0x62eadc0u, want, 18);
  kill(pid, SIGCONT); g_self_stop = 0;
  if (!fix_mb[0] && !fix_mb[1] && !fix_res) return;
  g_diag.enforced++;   /* (0011) */
  fprintf(f, "another payload changed what frame gen needs (motion blur %d %d, resolution %d): restored\n", fix_mb[0], fix_mb[1], fix_res);
  if (!g_enf_warned) { g_enf_warned = 1; notify("LILFORKgen: another mod changed the resolution or motion blur. LILFORKgen set them back"); }
}
/* mode switch with the game running: the routine in the game tears down (frees the memory), then allocates the other mode's size */
static int pipe_switch(pid_t pid, FILE *f, struct mh_state *s, uint32_t kind) {
#define SETF(field, val) do { __typeof__(s->field) _v = (val); kernel_proc_copyin(pid, &_v, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, field), sizeof _v); } while (0)
  if (kind != 8 || !g_has_lsfg) { fprintf(f, "mode switch -> %u refused: Lossless + Guard only\n", kind); return 0; }   /* (LILFORKgen) */
  fprintf(f, "mode switch -> %s %d%%\n", kind ? "LSFG" : "MihawkGen", kind ? LP_PIPES[kind - 1]->flow_pct : 0);
  { uint32_t tr = 0; kernel_proc_copyout(pid, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, disp_trip), &tr, 4);
    if (tr) { fprintf(f, "  refused: the game display changed, frame gen only returns after a game restart (0039)\n"); return 0; } }
  SETF(req_stop, 1);
  int i;
  for (i = 0; i < 60; i++) { usleep(100000); kernel_proc_copyout(pid, MH_STATE_ADDR, s, sizeof *s); if (s->stage == 9 || s->stage < 0) break; }
  if (s->stage != 9) { fprintf(f, "  teardown: stage=%d\n", s->stage); return 0; }
  SETF(pipe_kind, kind); SETF(size, kind_size(kind));
  SETF(after_stop, 0); SETF(rate_mode, 0); SETF(hist, 0u);
  SETF(stage, 0); SETF(req_stop, 0);
  for (i = 0; i < 60; i++) { usleep(100000); kernel_proc_copyout(pid, MH_STATE_ADDR, s, sizeof *s); if (s->stage == 3 || s->stage < 0) break; }
  fprintf(f, "  allocation: stage=%d rc_alloc=%#x va=%#lx stg=%#lx\n", s->stage, s->rc_alloc, s->va, s->stg);
  if (s->stage != 3 || !s->stg) return 0;
  g_stg = s->stg;
  int ok = pipe_upload(pid, f, s);
  fprintf(f, "  switch ok=%d\n", ok);
  return ok;
#undef SETF
}
int main(void) {
  mkdir("/data/lfg", 0777); mkdir("/data/lfg/mh", 0777);
  /* (fix 0002, idea by thegl0w) another copy already installed the hook in this game (a second launcher still alive): exit before
   * opening the log or touching the crash marker and the settings, which belong to the one running */
  { pid_t gp = find_game(); uint8_t hk[5];
    if (gp > 0 && !kernel_proc_copyout(gp, HOOK, hk, 5) && memcmp(hk, ORIG, 5)) { notify("LILFORKgen is already running. To load another version, restart the PS5"); return 1; } }
  /* (0010) the previous session's log is kept: after a kernel panic the console restarts, the launcher loads
   * again and before that deleted exactly the crash log. Its end says whether the session ended normally */
  int prev_end = -1;   /* -1 no previous log, 0 ended in the middle, 1 ended normally */
  /* (0036) one log: the launcher already opened this load's LFG_LOG.txt (and kept the previous one as LFG_LOG_prev.txt); here it only
   * appends. Running without the launcher, the file can grow: past the limit it becomes _prev */
  { FILE *o = fopen("/data/lfg/LFG_LOG.txt", "rb"); long cur = 0;
    if (o) { fseek(o, 0, SEEK_END); cur = ftell(o); fclose(o); }
    if (cur > 1024 * 1024) {   /* (LILFORKgen) 1 MB (era 4 MB) */ remove("/data/lfg/LFG_LOG_prev.txt"); rename("/data/lfg/LFG_LOG.txt", "/data/lfg/LFG_LOG_prev.txt"); } }
  { FILE *o = fopen("/data/lfg/LFG_LOG_prev.txt", "rb");
    if (o) { char tail[1024]; fseek(o, 0, SEEK_END); long sz = ftell(o); fseek(o, sz > 1000 ? sz - 1000 : 0, SEEK_SET);
      size_t n = fread(tail, 1, 1000, o); tail[n] = 0; fclose(o);
      prev_end = (strstr(tail, "game closed") || strstr(tail, "game closing") || strstr(tail, "hook returned")) ? 1 : 0; } }
  FILE *f = fopen("/data/lfg/LFG_LOG.txt", "a"); if (!f) return 1;
  setvbuf(f, NULL, _IONBF, 0);
  fprintf(f, "----- frame gen -----\n");
  g_diag.prev_end = prev_end;   /* (0011) */
  if (prev_end >= 0) fprintf(f, "previous load: %s (log in LFG_LOG_prev.txt)\n", prev_end ? "ended normally" : "ended early (crash, kernel panic, rest mode or console turned off)");
#ifdef NO_LSFG
  { char why[96]; g_has_lsfg = lp_pack_load("/data/lfg/lossless.pack", why, sizeof why, 0); snprintf(g_pack_msg, sizeof g_pack_msg, "%s", why); }   /* the player's own Lossless */
#endif
  settings_load(); player_id_load();
  if (!access(MODE_GUARD, F_OK)) {                     /* the last mode setup did not reach 15 s: it crashed */
    FILE *gm = fopen(MODE_GUARD, "r"); int bad = -1; if (gm) { if (fscanf(gm, "%d", &bad) != 1) bad = -1; fclose(gm); }
    remove(MODE_GUARD);
    /* (v1.2.1) only switches back when Lossless crashed. If it was the default itself (type 9),
     * almost always the game was just closed (or the console slept) before the 15 s: stays as it is. Before it went to "MihawkGen without Guard"
     * and was saved forever (without the character fix; seen in several v1.2 reports). */
    g_guard_msg = bad;
    /* (LILFORKgen) the marker is also left when the game is closed (or setup refused) within 15 s. Only a real crash counts:
     * the previous log must not end normally. Seen on a console: "previous load: ended normally" + "stopped early" */
    if (prev_end == 1) { fprintf(f, "setup marker from the previous load (kind %d) ignored: that load ended normally\n", bad); g_guard_msg = -2; }
    else if (bad != 9) {   /* (LILFORKgen) no MihawkGen to go back to: Lossless stays, with the lightest preset */
      notify("LILFORKgen: 60 FPS stopped early last time. If it keeps happening, send LFG_LOG_prev.txt");   /* (LILFORKgen) Performance is already the only preset */
    }
  }
  fprintf(f, "Lossless pack (/data/lfg/lossless.pack): %s\n", g_pack_msg);
  pid_t pid = find_game(); fprintf(f, "frame gen mode=%d pid=%d passes=%d kernels=%d total=%#llx\n", MODE, pid, MP_NPASSES, MP_NKERNELS, MP_OFF_TOTAL);
  if (pid < 0) { fclose(f); notify("LILFORKgen: open the game first"); return 1; }
  uint8_t cur[5]; kernel_proc_copyout(pid, HOOK, cur, 5);
  if (memcmp(cur, ORIG, 5)) { fprintf(f, "hook in use\n"); fclose(f); notify("LILFORKgen: hook already in use"); return 1; }
  /* (1440p, from thegl0w) output size = the game's swapchain: CSettingsManager::ApplySettings copies to these globals
   * before starting the video (the launcher calls us after the display buffers are registered). With boot3's 1440p (saida=1440)
   * it is 2560x1440: the 1440p pipes replace the 4K ones. Any other value (or not read) = 4K as before (only goes
   * to the log: the 4K path does not change). */
  { uint32_t ow = 0, oh = 0;
    if (kernel_proc_copyout(pid, BASE + 0xe7bba84, &ow, 4) || kernel_proc_copyout(pid, BASE + 0xe7bba88, &oh, 4)) ow = oh = 0;
    fprintf(f, "game output (swapchain): %ux%u\n", ow, oh);
    uint32_t mt0[2] = {0, 0};   /* (06/12) without the native mode table the game's display buffers are 4K (3840x2160), even with the
                                 * swapchain saying 2560x1440: read on a console (HDR, nativo=0), the game redraws the whole 32 MB
                                 * every frame. The 1440p pipes only wrote the first 14 MB of the 3rd buffer: the bottom part
                                 * of the screen stayed black in the generated frames. Without the table: 4K pipes, as on normal 4K */
    int nat0 = !kernel_proc_copyout(pid, BASE + 0x9aaacc0, mt0, 8) && mt0[0] == ow && mt0[1] == oh;
    uint8_t fmt0 = 0; kernel_proc_copyout(pid, MH_FMT_ADDR, &fmt0, 1);
    /* (06/12) HDR (format 24): even with the native table the game draws the display buffers in 4K (read on a console: the 32 MB
     * change every frame). With the 1440p pipes the bottom part of the generated frames was black and the menu came out chopped.
     * In HDR: 4K pipes; the scene stays at the native size (boot3) */
    if (nat0 && fmt0 == 24 && ((ow == 2560 && oh == 1440) || (ow == 1920 && oh == 1080))) {   /* any TV: in HDR the game draws 4K */
      fprintf(f, "output %ux%u native in HDR: 4K display buffers, 4K pipes\n", ow, oh); nat0 = 0; mt0[0] = mt0[1] = 0; }
    else if (((ow == 2560 && oh == 1440) || (ow == 1920 && oh == 1080)) && !nat0)
      fprintf(f, "output %ux%u without the native video mode table (%ux%u): 4K display buffers, 4K pipes\n", ow, oh, mt0[0], mt0[1]);
    if (((ow == 2560 && oh == 1440) || (ow == 1920 && oh == 1080)) && nat0) {   /* (1080p) the same for 1920x1080 */
      int r = (int)oh;
      lp_set_output(ow, oh); g_out_res = r; fprintf(f, "output %dp: %ux%u pipes; motion blur off\n", r, ow, oh);
      if (g_has_lsfg) {   /* (06/12) Lossless + Guard: the pack part for this output */
        char why[96]; g_has_lsfg = lp_pack_load("/data/lfg/lossless.pack", why, sizeof why, (uint32_t)r); snprintf(g_pack_msg, sizeof g_pack_msg, "%s", why);
        fprintf(f, "Lossless pack for %dp: %s\n", r, g_pack_msg); }
      if (!lp_out_ok(want_kind())) {   /* (6cfa5c0, only the mode part) saved mode without a pipe at this output */
        fprintf(f, "mode %d has no %dp pipe: lossless.pack has no part for this output\n", g_set.modo, r); g_has_lsfg = 0; }   /* (LILFORKgen) no MihawkGen: refused */
      uint32_t mt[2] = {0, 0};   /* native boot3: the video mode table constant {3840,2160} became the output size */
      g_native = !kernel_proc_copyout(pid, BASE + 0x9aaacc0, mt, 8) && mt[0] == ow && mt[1] == oh;
      fprintf(f, "video mode table: %ux%u (%s)\n", mt[0], mt[1], g_native ? "native: HUD and post at output size" : "4K display: HUD and post at 4K");
      int np = r == 1080 ? res1080n_pct() : res1440n_pct();
      if (g_native) fprintf(f, "scene scale (native %dp): %d%% = %ux%u\n", r, np, ow * np / 100, oh * np / 100);
    } }
  /* (0060) user request: the "game detected" notification comes at game launch and the PS5 almost never shows it (start screen);
   * until "60 FPS ON" there was nothing. This one comes ~10 s later, already on the loading screens */
  /* (LILFORKgen) Lossless only: without a valid lossless.pack for this output, nothing is written into the game (not even the allocation) */
  if (!g_has_lsfg) {
    fprintf(f, "frame gen not started: no valid lossless.pack for this output (%s)\n", g_pack_msg);
    if (strstr(g_pack_msg, "part:")) {   /* (LILFORKgen) pack found, but made by an old builder (4K part only) */
      char m[200]; snprintf(m, sizeof m, "LILFORKgen: your lossless.pack has no %dp part (old builder). Build it again with the builder from LILFORKgen (see README). 30 FPS for now", lp_out_1080() ? 1080 : 1440); notify(m);
    } else notify("LILFORKgen: 60 FPS needs lossless.pack from your own Lossless Scaling (see README). The game keeps running at 30 FPS");
    fclose(f); return 0;
  }
  notify("LILFORKgen: loading 60 FPS... it turns on when the game finishes loading");
  struct mh_state s; memset(&s, 0, sizeof s);
  s.fn_dmsize  = sym(pid, "libkernel.sprx", "sceKernelGetDirectMemorySize");
  s.fn_alloc   = sym(pid, "libkernel.sprx", "sceKernelAllocateDirectMemory");
  s.fn_map     = sym(pid, "libkernel.sprx", "sceKernelMapDirectMemory");
  s.fn_munmap  = sym(pid, "libkernel.sprx", "sceKernelMunmap");
  s.fn_release = sym(pid, "libkernel.sprx", "sceKernelReleaseDirectMemory");
  s.fn_submit  = sym(pid, "libSceAgcDriver.sprx", "sceAgcDriverSubmitDcb");
  s.fn_setflip = kernel_proc_getlong(pid, BASE + 0xa3eb6c0);
  s.pipe_kind = want_kind(); s.size = kind_size(s.pipe_kind); s.mode = MODE;
  /* list by pointer: if the last session with it crashed (marker still exists), turn it off */
  if (g_ib && !access("/data/lfg/ib_em_teste", F_OK)) { g_ib = 0; settings_save(); fprintf(f, "pointer list: previous session crashed, turned off\n"); }
  if (g_ib) { FILE *m = fopen("/data/lfg/ib_em_teste", "w"); if (m) fclose(m); } else remove("/data/lfg/ib_em_teste");
  s.use_ib = g_ib; s.margin = 128; s.use_grow = 1;
  fprintf(f, "pointer list (IB)=%d\n", g_ib);
  s.fn_mmap = sym(pid, "libkernel.sprx", "mmap");
  s.fn_wait = sym(pid, "libSceAgcDriver.sprx", "sceAgcDriverWaitUntilSafeForRendering");
  s.fn_fliprate = MODE == 2 ? sym(pid, "libSceVideoOut.sprx", "sceVideoOutSetFlipRate") : 0;
  s.fn_flipstatus = sym(pid, "libSceVideoOut.sprx", "sceVideoOutGetFlipStatus");
  s.fn_vblank = sym(pid, "libSceVideoOut.sprx", "sceVideoOutGetVblankStatus");   /* (0006) real screen frequency */
  s.fn_usleep = sym(pid, "libkernel.sprx", "sceKernelUsleep");
  s.fila_max = g_set.fila; s.fg_on = g_set.fg;
  s.mask_c1 = COMBOS[g_set.c_menu].mask; s.mask_c2 = COMBOS[g_set.c_fg].mask;
  disp_settle(pid, f);   /* (0039) */
  for (int i = 0; i < 2; i++) g_game[i] = kernel_proc_getlong(pid, BASE + 0xE3BEE20 + i * 32);
  g_disp0_ok = disp_read(pid, &g_disp0) && g_disp0.b0 == g_game[0] && g_disp0.b1 == g_game[1];   /* (0040) */
  if (!g_disp0_ok) fprintf(f, "game display changed while reading: the routine does not check the display this session\n");
  uint32_t gst[10]; kernel_proc_copyout(pid, BASE + 0xE7C6F80, gst, sizeof gst);
  g_gen = *(uint64_t *)&gst[2]; s.gen_idx = (int32_t)gst[1];
  fprintf(f, "3rd buffer: state=%u index=%u va=%#lx; our buffers=%u (4th: index %u, va %#lx)\n", gst[0], gst[1], g_gen,
          gst[9], gst[9] == 2 ? gst[1] + 1 : 0, gst[9] == 2 ? g_gen + 0x2000000 : 0);
  { uint32_t mt = 0; kernel_proc_copyout(pid, BASE + 0xE7C6F80 + 0x60, &mt, 4);   /* (0039) */
    fprintf(f, "3rd buffer: memory type %u%s\n", mt, mt == 12 ? " (HDR)" : mt == 11 ? " (SDR)" : " (old routine)");
    uint32_t rr[2] = {0}; kernel_proc_copyout(pid, BASE + 0xE7C6F80 + 0x64, rr, sizeof rr);   /* (0069) */
    if (rr[0]) fprintf(f, "3rd buffer: the game registered its display again %u time(s) (last format %u): 3rd buffer added again\n", rr[0], rr[1]); }
  { uint32_t ax[2] = {0}; kernel_proc_copyout(pid, BASE + 0xE7C6F80 + 0x28, ax, sizeof ax);   /* (0037) */
    fprintf(f, "game 2nd video output: %s; its table entry: %s\n", ax[1] ? "ON" : "off",
            ax[0] == 2 ? "returned" : ax[0] == 1 ? "kept, NOT returned" : "old routine (no 0037)"); }
  /* (fix 0005) clear notifications instead of "start the game with lpz_boot3 loaded" (the file does not even exist any more; issue #29):
   * state 0 = boot3 did not catch the game launch; state >3 = another tool wrote to this memory (e.g. mod menu
   * ARISE, issue #9: "uesphere/LSOPlug" in place of the state) */
  if (gst[0] != 2 || !g_gen) {
    fprintf(f, "3rd buffer missing: state=%#x\n", gst[0]); fclose(f);
    if (gst[0] == 0) notify("LILFORKgen: 60 FPS off - LILFORKgen must be loaded before the game. Close the game and open it again");
    else if (gst[0] > 3) notify("LILFORKgen: 60 FPS off - another mod uses the memory LILFORKgen needs. The game runs at 30 FPS");
    else notify("LILFORKgen: 60 FPS couldn't start. Close the game and open it again");
    return 1; }
  /* (0019) minimum time per game delivery: 28 ms in rdtsc (the game is 30 FPS = 33 ms; 60 FPS = 2x speed) */
  if (!g_tsc_mhz) { uint64_t a0 = rd_tsc(); usleep(200000); g_tsc_mhz = (rd_tsc() - a0) / 200000.0; }
  /* (0052) 28 -> 32.5 ms. v1.3.3 reports (NEH74W 48% late frames, 5H4FJL 15%): with a 60 FPS patch (VI-Patch, XML from
   * OnionHEN / PS Patch System), which lives together with us since v1.3.2, the game delivers every 28-31 ms; with the minimum at 28 ms it
   * got through, the generated frame did not fit in the 2 refreshes (queue 1 flip/delivery) and the image stuttered (ghosting, "stuck").
   * In v1.3.1 the minimum held at most 34 ms per session; in v1.3.3, 27 to 174 s. A game locked at 30 delivers at ~33.3 ms
   * (32.6 at least in good logs): 32.5 only catches the unlocked game */
  g_min_ticks = s.fn_usleep && access("/data/lfg/sem_piso", F_OK) ? (uint64_t)(32.5 * 1000.0 * g_tsc_mhz) : 0;   /* turned on by ov_update */
  fprintf(f, "minimum time per game frame: %s (clock %.1f MHz)\n", g_min_ticks ? "32.5 ms while frame gen is generating" : "off (/data/lfg/sem_piso)", g_tsc_mhz);
  /* extra frame: only with the 4th buffer (Private boot3). Running screen balance in units of 1 refresh (16.67 ms) */
  s.gen_idx2 = -1;
  if (gst[9] == 2) {
    /* off by default: with the GPU at its limit (city), the 2x network delayed the game (35 -> 36.6 ms) and made it worse. */
    g_gen2 = g_gen + 0x2000000; s.gen_idx2 = (int32_t)gst[1] + 1; s.dbl_on = !access("/data/lfg/quadro_extra", F_OK);
    s.dbl_ticks = (uint64_t)(16.6667 * 1000.0 * g_tsc_mhz);
    fprintf(f, "extra frame: on (clock %.1f MHz, display flip count)\n", g_tsc_mhz);
  }
  if (!s.fn_dmsize || !s.fn_alloc || !s.fn_map || !s.fn_munmap || !s.fn_release || !s.fn_submit || !s.fn_setflip || !s.fn_mmap || !s.fn_wait || !g_game[0] || !g_game[1]) {
    fclose(f); notify("LILFORKgen: 60 FPS couldn't start. Restart the game to try again"); return 1;
  }
  { const char *vc = vi_hard_conflict();   /* (0038) o VI-Patch tem prioridade */
    if (vc) { fprintf(f, "VI-Patch \"%s\" is on: it uses the same memory as LILFORKgen; nothing injected\n", vc); fclose(f);
      { char m[160]; snprintf(m, sizeof m, "LILFORKgen: 60 FPS off - turn off the VI-Patch option \"%s\" to use LILFORKgen", vc); notify(m); } return 1; }
    static uint8_t st0[0xF00]; int stbusy = 0;   /* (0038) the state page must be zeroed or ours */
    if (kernel_proc_copyout(pid, MH_STATE_ADDR, st0, sizeof st0)) { fprintf(f, "state not readable\n"); fclose(f); return 1; }
    if (*(uint64_t *)st0 != MH_MAGIC) for (size_t i = 0; i < sizeof st0; i++) stbusy |= st0[i];
    if (stbusy) { fprintf(f, "state area (%#llx) in use by another patch\n", (unsigned long long)MH_STATE_ADDR); fclose(f);
      notify("LILFORKgen: 60 FPS off - another mod uses the memory LILFORKgen needs. The game runs at 30 FPS"); return 1; } }
  /* builds everything before touching the game */
  if (kernel_proc_copyin(pid, &s, MH_STATE_ADDR, sizeof s)) { fprintf(f, "state write failed\n"); fclose(f); return 1; }
  _Static_assert(sizeof BLOB <= MH_BLOB_MAX && MH_BLOB_MAX <= EH_BLOB_MAX, "rotina grande demais");
  { uint64_t ehb = eh_cave_base(pid, f);   /* (0038) same calculation as boot3: the 3rd buffer routine sits at +0, the blob at +0x280 (0069) */
    if (!ehb || eh_make_exec(pid, ehb, f)) { fprintf(f, "code area in .eh_frame not available; nothing injected\n"); fclose(f);
      notify("LILFORKgen: 60 FPS couldn't start. Restart the game to try again"); return 1; }
    g_blob_addr = ehb + EH_BLOB_OFF; fprintf(f, "blob at %#lx\n", g_blob_addr); }
  int rc = eh_write(pid, MH_BLOB_ADDR, BLOB, sizeof BLOB);   /* (0038) a area continua executavel */
  uint8_t chk[16]; kernel_proc_copyout(pid, MH_BLOB_ADDR, chk, 16);
  if (rc || memcmp(chk, BLOB, 16)) { fprintf(f, "blob write failed\n"); fclose(f); notify("LILFORKgen: 60 FPS couldn't start. Restart the game to try again"); return 1; }
  uint64_t magic = MH_MAGIC; kernel_proc_copyin(pid, &magic, MH_STATE_ADDR, 8);
  int32_t rel = (int32_t)(MH_BLOB_ADDR - (HOOK + 5));
  uint8_t mine[5] = {0xe8}; memcpy(mine + 1, &rel, 4);
  rc = write_code(pid, HOOK, mine, 5); fprintf(f, "hook rc=%d\n", rc);
  /* controller hook: swaps the scePadReadState pointer in the game's GOT */
  uint64_t pad_orig = kernel_proc_getlong(pid, MH_PAD_GOT), pad_mine = MH_BLOB_ADDR + BLOB_PAD_OFF;
  int pad_rc = -1;
  if (pad_orig && pad_orig != pad_mine) {
    kernel_proc_copyin(pid, &pad_orig, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, fn_padread), 8);
    pad_rc = write_code(pid, MH_PAD_GOT, &pad_mine, 8);
  }
  fprintf(f, "controller: scePadReadState=%#lx hook rc=%d\n", pad_orig, pad_rc); g_diag.pad_rc = pad_rc;
  /* (0009) 60 FPS in menus and cutscenes: the game's 30 Hz request goes through the blob. Only swaps if the GOT really points to the
   * system function (another mod may have swapped it before: then it stays as it is) */
  uint64_t rate_orig = kernel_proc_getlong(pid, MH_RATE_GOT), rate_mine = MH_BLOB_ADDR + BLOB_RATE_OFF;
  int rate_rc = -1;
  if (rate_orig && rate_orig == s.fn_fliprate) {
    kernel_proc_copyin(pid, &rate_orig, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, fn_rate_game), 8);
    rate_rc = write_code(pid, MH_RATE_GOT, &rate_mine, 8);
  }
  fprintf(f, "game flip rate: sceVideoOutSetFlipRate=%#lx (system %#lx) hook rc=%d\n", rate_orig, s.fn_fliprate, rate_rc); g_diag.rate_rc = rate_rc;
  if (rate_rc == 0) { uint32_t one = 1; kernel_proc_copyin(pid, &one, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, rate_hooked), 4); }   /* (0020) */
  if (pad_rc != 0) { char ip[32], m[160];   /* (v1.2.1) without the controller hook the menu does not open (seen on 7.00) */
    if (web_ip(ip, sizeof ip)) snprintf(m, sizeof m, "LILFORKgen: controller shortcut not available here. Change settings at http://%s:%d", ip, WEB_PORT);
    else snprintf(m, sizeof m, "LILFORKgen: controller shortcut not available on this console");
    notify(m); }
#define RD() kernel_proc_copyout(pid, MH_STATE_ADDR, &s, sizeof s)
#define SETI(field, val) do { int32_t _v = (val); kernel_proc_copyin(pid, &_v, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, field), 4); } while (0)
  int i;
  for (i = 0; i < 50; i++) { usleep(100000); RD(); if (s.stage == 3 || s.stage < 0) break; }
  fprintf(f, "allocation: stage=%d fmt=%d rc_alloc=%#x rc_map=%#x va=%#lx stg=%#lx\n", s.stage, s.fmt, s.rc_alloc, s.rc_map, s.va, s.stg);
  g_disp_fmt = s.fmt == 24 ? 50u : 56u;
  g_hdr = s.fmt == 24; g_hdr_now = g_hdr; g_hdr_novec = g_hdr;
  { int reg = -1; FILE *tr = fopen("/data/lfg/tela_reg", "r"); if (tr) { if (fscanf(tr, "%d", &reg) != 1) reg = -1; fclose(tr); }
    FILE *th = fopen("/data/lfg/tela_hdr", "w"); if (th) { fprintf(th, "%d %d\n", g_hdr, reg); fclose(th); } }   /* (06/12) HDR seen + PS5 option */   /* (06/12) boot3 reads it at the next launch */   /* (0044) HDR starts without vectors */
  if (g_hdr && access("/data/lfg/hdr_avisado", F_OK)) {   /* (0013) once per console */
    FILE *ha = fopen("/data/lfg/hdr_avisado", "w"); if (ha) fclose(ha);
    }   /* (0041) no "experimental" notification: HDR is a normal mode (Performance only: the game gives no vectors in HDR, 0044) */
     /* HDR: the display buffers (the game's and ours) are 2:10:10:10 words, in PQ */
  if (g_hdr) { fprintf(f, "HDR: 10-bit display buffers (format 24), descriptors as 2_10_10_10; Guard %s\n", g_hdr_guard ? "on" : "stopped (hdr_guard=0)");
  }
  if (g_hdr) { apply_live(pid); ui_push(pid); }   /* the Guard switches (stopped in HDR) apply before building the pipe */
  g_stg = s.stg;
  if (s.stage == 3 && g_stg) {   /* staging area test: 64 bytes there and back */
    uint8_t t1[64], t2[64]; for (int j = 0; j < 64; j++) t1[j] = (uint8_t)(j * 7 + 1);
    int r1 = kernel_proc_copyin(pid, t1, g_stg, 64), r2 = kernel_proc_copyout(pid, g_stg, t2, 64);
    fprintf(f, "pass-through test: copyin=%d copyout=%d equal=%d\n", r1, r2, !memcmp(t1, t2, 64));
    if (r1 || r2 || memcmp(t1, t2, 64)) g_stg = 0;
  }
  if (g_guard_msg != -2) fprintf(f, "protection: setup of kind %d crashed last session; back to mode %d\n", g_guard_msg, g_set.modo);
  guard_set(s.pipe_kind);
  /* (LILFORKgen) no HDR: in HDR the PS5 always sends 4K to the screen, and LILFORKgen only supports 1440p/1080p (stability).
   * The frame gen is not set up: the same path as any other refusal, the game keeps running at 30 FPS and the notification gives the reason. */
  if (g_hdr) { fprintf(f, "HDR: not supported in LILFORKgen (SDR 1440p/1080p only), frame gen not set up\n"); g_why = " - HDR is not supported: turn HDR off in the PS5 settings and restart the game"; }
  /* (LILFORKgen) only 1440p/1080p: if the output stayed at 4K (boot3 could not apply 1440p/1080p), the frame gen is not set up */
  if (!g_has_lsfg) { fprintf(f, "lossless.pack missing or without this output: %s\n", g_pack_msg);
    g_why = " - Lossless is needed: build lossless.pack from your own Lossless Scaling (see README) and copy it to /data/lfg/"; }
  int out4k = !g_hdr && !lp_out_small();
  if (out4k) { fprintf(f, "4K output (1440p/1080p not applied): LILFORKgen does not run at 4K, frame gen not set up\n"); g_why = " - the game stayed at 4K output (1440p/1080p could not be applied, see LFG_LOG.txt)"; }
  int ok = s.stage == 3 && g_stg && !g_hdr && !out4k && g_has_lsfg ? pipe_upload(pid, f, &s) : 0;
  if (ok && MODE == 1) {
    uint32_t mark = 0;
    uint32_t prog = 0, lastprog = 0;
    for (i = 0; i < 60; i++) {
      usleep(100000); RD(); if (s.stage < 0) break;
      kernel_proc_copyout(pid, g_va + MP_OFF_MARK, &prog, 4);
      if (prog != lastprog) { fprintf(f, "  t=%d00ms stage done=%#x (pass %d)\n", i + 1, prog, (int)prog - 0x1001); lastprog = prog; }
      kernel_proc_copyout(pid, g_va + MP_OFF_MARK + 64, &mark, 4); if (mark == MH_DONE_VALUE) break;
    }
    fprintf(f, "photo: stage=%d rc_submit=%#x marker=%#x after %d00 ms\n", s.stage, s.rc_submit, mark, i + 1);
    if (mark == MH_DONE_VALUE) {
      dump(pid, img_addr(MP_IMG_SNAP0), 960 * 540 * 4, "/data/lfg/mh/entrada0.rgba");
      dump(pid, img_addr(MP_IMG_SNAP1), 960 * 540 * 4, "/data/lfg/mh/entrada1.rgba");
      int fin = 0; for (int q = 0; q < MP_NPASSES; q++) if (MP_PASSES[q].mode == 0) fin = q;
      int last_flow = MP_PASSES[fin].img[2], last_mask = MP_PASSES[fin].img[3];
      dump(pid, img_addr(last_flow), MP_IMAGES[last_flow].w * MP_IMAGES[last_flow].h * 8, "/data/lfg/mh/fluxo.rgba16f");
      dump(pid, img_addr(last_mask), MP_IMAGES[last_mask].w * MP_IMAGES[last_mask].h * 8, "/data/lfg/mh/mascara.rgba16f");
      /* generated frame: 3840x2160 -> 1920x1080 (one pixel out of every 2) */
      uint8_t *big = malloc(0x1fe0000); uint32_t *half = malloc(1920 * 1080 * 4);
      if (big && half && !kernel_proc_copyout(pid, g_gen, big, 0x1fe0000)) {
        for (int y = 0; y < 1080; y++) for (int x = 0; x < 1920; x++) {
          uint32_t sx = x * 2, sy = y * 2;
          size_t local = ((sy << 4) & 0x70u) ^ ((sy << 5) & 0xf00u) ^ ((sy << 9) & 0x1000u) ^ ((sy << 8) & 0x4000u) ^
                         ((sx << 2) & 0x0cu) ^ ((sx << 5) & 0x380u) ^ ((sx << 4) & 0x400u) ^ ((sx << 6) & 0x800u) ^ ((sx << 9) & 0xa000u);
          size_t off = ((size_t)(sy / 128) * 30 + sx / 128) * 0x10000 + local;
          half[y * 1920 + x] = *(uint32_t *)(big + off);
        }
        FILE *o = fopen("/data/lfg/mh/gerado.rgba", "wb"); if (o) { fwrite(half, 4, 1920 * 1080, o); fclose(o); }
      }
      fprintf(f, "files saved (flow %dx%d)\n", MP_IMAGES[last_flow].w, MP_IMAGES[last_flow].h);
    }
  } else if (ok && MODE == 2) {
#ifdef AUTO
    g_web_pid = pid; web_open();
    if (!g_vg_hold) { char hm[160]; snprintf(hm, sizeof hm, "LILFORKgen: 60 FPS ON. Menu: hold %s", COMBOS[g_set.c_menu].name);   /* (0042) */
      notify(hm); }
#else
    notify("LILFORKgen: MihawkGen ON for 30 s");
#endif
    uint64_t lc = 0, lg = 0;
#ifdef AUTO
    /* automatic mode: on until the game closes (the game closing frees everything by itself) */
    int t_switch = 0, t_vg_on = 0, trip_told = 0, rest_stop = 0, rest_held = 0, rest_q = 0, pw_told = 0; uint64_t gen_switch = 0;
    /* (0070) issues #83/#90: with the game + frame gen, the PS5 froze when suspending/waking up. 0051 only went quiet AFTER the game
     * was suspended, with the 60 Hz lock, the injection into the GPU queue and the 58 MiB of memory still in the game. Now: the PS5 started
     * suspending (system flags, every 20 ms) -> turns off the frame gen with the game still running, returns everything and exits. On
     * wake-up the game stays at 30 FPS until it is reopened (the launcher notifies). Idea and flags from PR #95 (melon0918) */
    lpz_power_open(f);
    for (int t = 0; ; t++) {
      if (!trip_told && g_gone_pid != pid && !g_game_paused) {   /* (0039) */
        uint32_t tr = 0; kernel_proc_copyout(pid, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, disp_trip), &tr, 4);
        if (tr) { trip_told = 1; fprintf(f, "t=%d the game display changed (buffers/HDR-SDR/reset): frame gen stopped until the game restarts\n", t); fflush(f);
          notify("LILFORKgen: 60 FPS paused (display mode changed). Restart the game to turn it back on"); } }
      /* (0051) issues #83/#90/#84: with the game suspended (rest mode) the injector stays QUIET: no port 7979 open, no
       * writing to disk (the fsync every 5 s), checking the game state once per second instead of 100 times. Reports: the PS5 did not
       * wake up on the 2nd rest (or froze going in) only with the game + frame gen running; since v1.3, which brought the fsync (0010)
       * and the launcher stamp (0002) writing to disk every 5 s during rest mode */
      if (g_game_paused && g_gone_pid != pid) {
        if (g_web >= 0) { web_close(); fprintf(f, "t=%d rest mode: port 7979 closed until the game is back\n", t); }
        sleep(1); int st = game_state(pid);
        if (st == 2) g_gone_pid = pid; else if (st == 1) continue; else g_game_paused = 0;
      }
      if (g_web < 0 && t % 2 == 0 && !g_game_paused) web_open();       /* (the launcher releases the port when it starts the injector) */
      for (int q = 0; q < 100; q++) {                /* controller: 100 reads per second */
        if (g_web >= 0) web_poll(10); else usleep(10000);   /* waits while serving the page */
        if (g_gone_pid == pid) break;                 /* (0007) the game is closing: do not touch it any more */
        /* (0072) the PS5 is going into rest mode (1st notice, ~130 ms before freezing the game): pauses our lists on the GPU and
         * stays; on wake-up (game running and system normal again) it turns back on by itself, without restarting the game */
        if ((q & 1) == 0 && !g_game_paused) { int pw = lpz_power_ok();
          if (!pw && !rest_held) { rest_held = 1; rest_q = 0; SETI(rest_hold, 1); g_diag.pauses++; fprintf(f, "t=%d the PS5 is going to rest mode: frame gen paused (no lists on the GPU)\n", t); fflush(f); }
          else if (pw && rest_held) { rest_held = 0; SETI(rest_hold, 0); fprintf(f, "t=%d the PS5 woke up: frame gen back\n", t); } }
        if (g_pw_off && !pw_told) { pw_told = 1; fprintf(f, "t=%d rest mode: different system signal on this console (info=%#llx status=%#llx): rest mode warning turned off (0073)\n", t, (unsigned long long)g_pw_last[0], (unsigned long long)g_pw_last[1]); }
        if (rest_held) { if (!g_game_paused && game_state(pid) == 1 && !g_self_stop) g_game_paused = 1; if (g_game_paused) break;
          if (++rest_q >= 300) {   /* (0073) 3 s and the game did not freeze: false alarm; ignore these bits and go back (menu and frame gen) */
            uint64_t ib = lpz_power_false_alarm(); rest_held = 0; SETI(rest_hold, 0);
            fprintf(f, "t=%d false rest mode warning (the game kept running 3 s): bits %#llx ignored (info=%#llx status=%#llx), frame gen back (0073)\n",
                    t, (unsigned long long)ib, (unsigned long long)g_pw_last[0], (unsigned long long)g_pw_last[1]); fflush(f); }
          continue; }   /* paused: no menu, no GPU measuring until wake-up */
        if (g_game_paused) {                          /* (0008) stopped/suspended (rest mode): only checks the state, without touching */
          int st = game_state(pid); if (st == 2) { g_gone_pid = pid; break; } if (st == 1) continue; g_game_paused = 0; }
        uint32_t pb[3] = {0, 0, 0}; kernel_proc_copyout(pid, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, pad_buttons), pb, 12);
        uint32_t b = pb[0]; g_taps = pb[2];   /* (0020) pad_or: what was pressed since the last read */
        if (pb[2]) { uint32_t z = 0; kernel_proc_copyin(pid, &z, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, pad_or), 4); }
        struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
        menu_tick(pid, b, (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000, f);
        menu_present(pid, f, &s, (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
        if (s.stage == 5 && s.pipe_kind >= 1 && s.pipe_kind <= LP_NPIPES && (q & 1) == 0) gpu_time_sample(pid, &s);
      }
      if (t % 5 == 4 && !g_game_paused) { fflush(f); fsync(fileno(f)); }   /* (0051) no disk with the game suspended */   /* (0023: fflush first; the lines stayed in the process buffer) (0010) to disk every 5 s: the last lines survive a panic */
      if (g_gone_pid == pid) { fprintf(f, "t=%d game closing: stopped touching its memory, generated=%lu\n", t, s.gen_frames); fclose(f); return 0; }
      if (rest_stop) { web_close(); g_rest_stop = 1;   /* (0070) */
        remove(MODE_GUARD); remove("/data/lfg/ib_em_teste");   /* not a crash: the protection does not switch the mode next time */
        fprintf(f, "t=%d the PS5 started going to rest mode: turning frame gen off before suspend\n", t); fflush(f); break; }
      { /* (0008) game stopped/suspended (rest mode): pause everything until it runs again */
        static int was_paused; static uint64_t calls0; static int t_calls = -1, still_logged;
        if (g_game_paused != was_paused) { was_paused = g_game_paused; if (g_game_paused) g_diag.pauses++;   /* (0011) */
          fprintf(f, "t=%d game %s (stat=%d flag=%#lx)\n", t, g_game_paused ? "stopped/suspended: paused, not touching its memory" : "running again: resumed", g_last_stat, g_last_flag);
          t_calls = -1; }
        if (g_game_paused) continue;
        if (s.calls != calls0 || t_calls < 0) { calls0 = s.calls; t_calls = t; still_logged = 0; }
        else if (t - t_calls >= 3 && !still_logged) { still_logged = 1; game_state(pid);
          fprintf(f, "t=%d game has not flipped a frame for %d s (stat=%d flag=%#lx)\n", t, t - t_calls, g_last_stat, g_last_flag); } }
      if (t % 10 == 9) gpu_time_report(f);
      { static uint32_t last_held; if (s.game_rate_held != last_held && t % 10 == 0) {   /* (0009) */
          fprintf(f, "t=%d the game asked for 30 Hz (menu/cutscene): kept at 60 Hz (%u of %u requests, last=%d)\n", t, s.game_rate_held, s.game_rate_calls, s.game_rate_last);
          last_held = s.game_rate_held; } }
      { static uint32_t last_fast; if (s.fast_n != last_fast && t % 10 == 0) {   /* (0019) */
          fprintf(f, "t=%d 32.5 ms minimum: held the game %u ms in total (it was going above 30 FPS)\n", t, s.fast_n / 2);
          /* (0052) the game wants to go past 30 FPS all the time: a 60 FPS patch is on. Notify once */
          { static uint32_t base_fast; static int t_base = -1, told;
            if (t_base < 0 || t - t_base >= 60) { base_fast = last_fast; t_base = t; }
            if (!told && s.fast_n / 2 - base_fast / 2 >= 5000) { told = 1;
              fprintf(f, "  the game wants more than 30 FPS (60 FPS patch on?)%s\n", vi_on("60 FPS") ? ": VI-Patch 60 FPS is on" : "");
              notify(vi_on("60 FPS") ? "LILFORKgen: turn off VI-Patch's 60 FPS option - LILFORKgen already makes it 60 FPS"
                                     : "LILFORKgen: a 60 FPS game patch is on. Turn it off - LILFORKgen already makes it 60 FPS"); } }
          last_fast = s.fast_n; } }
      { static int32_t last_fix; if (s.rate_fix != last_fix) { fprintf(f, "t=%d the game went back to 30 Hz: 60 Hz again (%d times)\n", t, s.rate_fix); last_fix = s.rate_fix; } }
      if (t % 5 == 2) enforce_needs(pid, f, s.calls);   /* another patch changed resolution / motion blur? restore */
      if (g_rb_hold && t % 5 == 4 && s.stage == 5) {   /* (1440p) rebuild failed or no valid textures: try again */
        if (g_native && (!g_ext_addr[0] || !g_ext_addr[1])) ext_scan(pid, f);
        int r = lsfg_rebuild(pid, f, &s); fprintf(f, "t=%d rebuild again: ok=%d\n", t, r); }
      {   /* tearing: the game may ask for a flip without vsync; the routine in the game flips on vsync (the /data/lfg/sem_vsync file turns this off) */
        static uint32_t last_fm = 0xffffffffu, last_fv = 0xffffffffu;
        FILE *sv = fopen("/data/lfg/sem_vsync", "rb"); uint32_t fv = sv ? 0u : 1u, fm = 0; if (sv) fclose(sv);
        if (fv != last_fv) { kernel_proc_copyin(pid, &fv, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, force_vsync), 4); last_fv = fv; }
        kernel_proc_copyout(pid, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, game_flip_mode), &fm, 4);
        if (fm != last_fm) { fprintf(f, "t=%d display flip: game mode=%u (%s), force vsync=%u\n", t, fm, fm == 1 ? "vsync" : (fm == 2 || fm == 3 || fm == 6) ? "NO vsync: tearing" : "other", fv); last_fm = fm; }
      }
      RD(); ov_update(pid, &s);
      if (s.stage == 5 && want_kind() != s.pipe_kind && !g_menu_open && !lp_out_ok(want_kind())) {   /* (1440p) mode without a pipe at this output */
        static const int K2M0[] = {0, 1, 1, 1, 2, 4, 3, 5, 6, 7};
        fprintf(f, "mode %u has no pipe for output %ux%u: keeping mode %u\n", want_kind(), g_out_w, g_out_h, s.pipe_kind);
        g_set.modo = s.pipe_kind <= 9 ? K2M0[s.pipe_kind] : 7;
        snprintf(g_msg, sizeof g_msg, "  Not at %dp: %s", g_out_res, MODO_NAME[g_set.modo]); ui_push(pid);
        notify(g_set.modo == 6 ? "LILFORKgen: Lossless at this resolution needs a new lossless.pack (LPZ Lossless Builder)" : "LILFORKgen: this mode needs 4K output - set Output resolution to 4K (restart)");
      }
      if (s.stage == 5 && want_kind() != s.pipe_kind && !g_menu_open) {   /* only after closing the menu: no mode changes in between */
        guard_set(want_kind());   /* mode switch from the menu: tears down and builds the other one */
        { char nm[96]; snprintf(nm, sizeof nm, "LILFORKgen: switching to %s, a few seconds...", MODO_NAME[g_set.modo]); notify(nm); }   /* (0027) */
        uint32_t old_kind = s.pipe_kind; int r = pipe_switch(pid, f, &s, want_kind());
        { char nm[96]; snprintf(nm, sizeof nm, r ? "LILFORKgen: %s ready" : "LILFORKgen: %s didn't work - back to the previous mode", MODO_NAME[g_set.modo]); notify(nm); }
        snprintf(g_msg, sizeof g_msg, r ? "  Ready: %s" : "  Switch failed: reverting", MODO_NAME[g_set.modo]);
        if (!r) { static const int K2M[] = {0, 1, 1, 1, 2, 4, 3, 5, 6, 7}; g_set.modo = old_kind <= 9 ? K2M[old_kind] : 1; if (old_kind >= 1 && old_kind <= 3) g_set.fluxo = (int)old_kind - 1; pipe_switch(pid, f, &s, old_kind); }
        ui_push(pid);
        RD(); t_switch = t; gen_switch = s.gen_frames;
      }
      if ((g_modo_saved != g_set.modo || g_fluxo_saved != g_set.fluxo) && want_kind() == s.pipe_kind && t - t_switch >= 10 && s.gen_frames > gen_switch + 200) {
        g_modo_saved = g_set.modo; g_fluxo_saved = g_set.fluxo; settings_save(); fprintf(f, "mode %d confirmed and saved\n", g_set.modo);
      }
      if (g_guard_on && t - g_guard_t >= 15 && s.stage == 5 && s.gen_frames + s.solo_frames > g_guard_frames + 300) { remove(MODE_GUARD); g_guard_on = 0; fprintf(f, "protection: mode %u ok\n", s.pipe_kind); }
      if (!g_guard_on && g_guard_t < 0) { g_guard_t = t; g_guard_frames = s.gen_frames + s.solo_frames; g_guard_on = 1; }
      if (t == 30 && g_ib && s.gen_frames + s.solo_frames > 300) { remove("/data/lfg/ib_em_teste"); fprintf(f, "pointer list: ok\n"); }
      if (g_hdr) { FILE *hv = fopen("/data/lfg/hdr_com_vetores", "rb"); int arq = hv != NULL; if (hv) fclose(hv);   /* (0041/0044) */
        /* (0044) TESTED 03/12 (test43): in HDR not even the 2304x1296 one (same descriptor as SDR) brings vectors - with them the image is
         * all noisy (the main session had already seen it: read raw and scene). In HDR the vectors stay OFF as in
         * v1.3.1; /data/lfg/hdr_com_vetores (only for testing) turns them on, and even then never with the temporary texture (2304x1312) */
        int prov = g_ext_w[0] && abs((int)g_ext_h[0] * 16 - (int)g_ext_w[0] * 9) > 16;
        int nv = !arq || prov;
        if (nv != g_hdr_novec) { g_hdr_novec = nv; apply_live(pid); ui_push(pid); g_ov_dirty = 1;
          fprintf(f, "t=%d HDR: game vectors %s (%s, %ux%u)\n", t, nv ? "OFF" : "on",
                  prov ? "temporary loading texture" : arq ? "file hdr_com_vetores" : "HDR default", g_ext_w[0], g_ext_h[0]); } }
      if (g_hdr) { FILE *hg = fopen("/data/lfg/hdr_sem_guard", "rb"); int on = hg == NULL; if (hg) fclose(hg);   /* file present: plain generator in HDR */
        if (on != g_hdr_guard) { g_hdr_guard = on; apply_live(pid); ui_push(pid); fprintf(f, "t=%d HDR: Guard %s (file hdr_sem_guard)\n", t, on ? "on" : "stopped"); } }
      if (t == 20 || (t > 0 && t % 120 == 0)) space_report(f, &s);
      if (g_vg_hold && s.stage == 5 && (g_vg_early || t % 5 == 0) && s.pipe_kind >= 1 && s.pipe_kind <= LP_NPIPES && LP_PIPES[s.pipe_kind - 1]->need_ext) {
        uint64_t a0 = g_ext_addr[0], a1 = g_ext_addr[1], a2 = g_ext_addr[2];
        int r = 0;
        if (g_vg_early) {   /* (0034) without the intro: the textures are already the final ones; waits for the 3D scene to show up in the depth */
          static int live, full, logt = -100, last_ok = -1;
          uint32_t nz, chg, nz2 = 0, chg2 = 0;
          int ok = dp_probe(pid, 0, g_ext_addr[1], g_ext_w[1], g_ext_h[1], &nz, &chg), tot = ok * 64;
          int ok2 = g_ext_addr[6] ? dp_probe(pid, 1, g_ext_addr[6], g_ext_w[6], g_ext_h[6], &nz2, &chg2) : 0;   /* the other candidate */
          (void)ok2;
          if (nz2 > nz) { nz = nz2; chg = chg2; }
          int has = ok && nz * 5 >= (uint32_t)tot;              /* >= 20% of the samples with content (the same cut as the GPU counter) */
          full = has ? full + 1 : 0;
          live = has && chg * 50 >= (uint32_t)tot ? live + 1 : 0; /* and >= 2% changing from one second to the next */
          if (t - logt >= 5 || ok != last_ok) { logt = t; last_ok = ok; fprintf(f, "t=%d game started? depth %u of %d with content, %u changed (read %d of 16)\n", t, nz, tot, chg, ok); }
          r = live >= 2 || full >= 10 || (!ok && t >= 10);       /* scene alive 2 s; or full and still 10 s (pause); or no read: 10 s */
          if (r) fprintf(f, "t=%d game started (%s)\n", t, live >= 2 ? "3D scene in depth" : full >= 10 ? "depth filled" : "no depth read: by time");
        } else if (ext_scan(pid, f) && ext_ready() && g_ext_w[0] <= 2580 && g_ext_h[0] <= 1452) {
          int ch = g_ext_addr[0] != a0 || g_ext_addr[1] != a1 || g_ext_addr[2] != a2;
          r = ch ? lsfg_rebuild(pid, f, &s) : 1;
        }
        {
          if (r) { g_vg_hold = 0; g_vg_early = 0; g_vg_started = 1; apply_live(pid); t_vg_on = t; fprintf(f, "t=%d game vectors ready: frame gen on\n", t);
                   { char hm[160], ip[32]; g_web_pid = pid; web_open();
      (void)ip; snprintf(hm, sizeof hm, "LILFORKgen: 60 FPS ON. Menu: hold %s", COMBOS[g_set.c_menu].name);   /* (0042) */
      notify(hm); } }
        }
        RD();
      }
      if (!g_vg_hold && t_vg_on >= 0 && (t == t_vg_on + 30 || t == t_vg_on + 120) && s.stage == 5 && s.pipe_kind >= 1 && s.pipe_kind <= LP_NPIPES && LP_PIPES[s.pipe_kind - 1]->need_ext) {
        uint64_t a0 = g_ext_addr[0], a1 = g_ext_addr[1], a2 = g_ext_addr[2];
        fprintf(f, "t=%d new search for game textures\n", t);
        int sc = ext_scan(pid, f);
        if ((sc && (g_ext_addr[0] != a0 || g_ext_addr[1] != a1 || g_ext_addr[2] != a2) && g_ext_w[0] <= 2580 && g_ext_h[0] <= 1452) ||
            (g_native && (!g_ext_addr[0] || !g_ext_addr[1]))) {   /* (643f57c) dropped outside the map: lsfg_rebuild pauses the frame gen */
          int r = lsfg_rebuild(pid, f, &s); fprintf(f, "  textures changed: tables and lists rebuilt ok=%d\n", r);
        }
        RD();
      }
      /* depth: every frame the GPU counts how many samples of each candidate have content (e[4] the chosen one,
       * e[5] the other). While driving, the game's is full and the other (the menu's) empty; if the chosen one stays empty for 2 s and the
       * other is full, swap (tables rebuilt). The one that proves to have content is preferred in later searches. */
      if (!g_vg_hold && s.stage == 5 && s.pipe_kind >= 1 && s.pipe_kind <= LP_NPIPES && LP_PIPES[s.pipe_kind - 1]->need_ext) {
        static int empty, logt = -100; int ei = -1;
        for (uint32_t i = 0; i < g_lp->nimages; i++) if (g_lp->images[i].w == 64 && g_lp->images[i].h == 1 && g_lp->images[i].fmt == 22) ei = (int)i;
        uint32_t mx[6] = {0, 0, 0, 0, 0, 0}, e[6];
        if (ei >= 0) for (int q = 0; q < 12; q++) { if (!kernel_proc_copyout(pid, lp_img_addr(ei), e, 24)) for (int z = 0; z < 6; z++) if (e[z] > mx[z]) mx[z] = e[z]; usleep(3000); }
        uint32_t smp = (mx[0] / 4u) * (mx[1] / 4u);
        if (smp && mx[4] > smp / 5u && !g_dp_good) { g_dp_good = g_ext_addr[1]; fprintf(f, "t=%d depth %#lx has content: locked\n", t, g_dp_good); }
        /* fallback (only if the known one does not exist this session): swaps once to the one with content; once locked, never */
        empty = (!g_dp_good && smp && g_ext_addr[6] && mx[4] < smp / 100u && mx[5] > smp / 20u) ? empty + 1 : 0;
        if (t - logt >= 10) { logt = t; fprintf(f, "t=%d depth: chose %#lx with content %u, other %#lx with %u (of %u samples), changed %u\n", t, g_ext_addr[1], mx[4], g_ext_addr[6], mx[5], smp, mx[2]); }
        if (empty >= 2) {
          empty = 0;
          uint64_t ta = g_ext_addr[1]; uint32_t tw = g_ext_w[1], th = g_ext_h[1], tsw = g_ext_sw[1], td[8];
          memcpy(td, g_ext_desc[1], sizeof td);
          g_ext_addr[1] = g_ext_addr[6]; g_ext_w[1] = g_ext_w[6]; g_ext_h[1] = g_ext_h[6]; g_ext_sw[1] = g_ext_sw[6]; memcpy(g_ext_desc[1], g_ext_desc[6], sizeof td);
          g_ext_addr[6] = ta; g_ext_w[6] = tw; g_ext_h[6] = th; g_ext_sw[6] = tsw; memcpy(g_ext_desc[6], td, sizeof td);
          int r = lsfg_rebuild(pid, f, &s);
          fprintf(f, "t=%d depth empty (%u of %u): switched to %#lx, rebuilt ok=%d\n", t, mx[4], smp, g_ext_addr[1], r);
        }
      }
      if (find_game() != pid) { fprintf(f, "game closed after %d s, generated=%lu\n", t, s.gen_frames); fclose(f); return 0; }
      RD();
      if (t == 10 || t == 30 || t == 90 || (t > 90 && t % 120 == 0)) pace_report(f, &s);
      if (s.stage == 5) trip_sample(&s);
      if (t % 30 == 0) trip_report(f, t, &s);
      { /* (0006) real screen frequency: the frame gen is made for 60 Hz; at 120 Hz the pacing breaks (issue #42) */
        /* (0050) issues #82/#75: the loop's "t" is NOT a clock second (a step takes more or less time depending on the work);
         * dividing by it gave 171/185/136 Hz followed by ~70 Hz on a 60 Hz TV (reports 4NLHQW, HX5UCD, 3B65EK) and the
         * 120 Hz notification came by itself. Now it measures with the real clock (CLOCK_MONOTONIC) and only notifies with 2 windows in a row between 100 and
         * 140 Hz (real 120 Hz always gives ~120; a counter jump after loading does not last more than one window) */
        static uint64_t vb0, vms0; static int vt0 = -1, hz_logged, hz120_warned, hz_hi;
        struct timespec vts; clock_gettime(CLOCK_MONOTONIC, &vts); uint64_t vms = (uint64_t)vts.tv_sec * 1000 + vts.tv_nsec / 1000000;
        if (s.vbl_count && (vt0 < 0 || vms - vms0 >= 5000)) {
          if (vt0 >= 0 && s.vbl_count > vb0) {
            double hz = (double)(s.vbl_count - vb0) * 1000.0 / (double)(vms - vms0); g_diag.hz = (int)(hz + 0.5);   /* (0011) */
            int hi = hz > 100 && hz < 140; hz_hi = hi ? hz_hi + 1 : 0;
            if (!hz_logged || (hz > 100) != (hz_logged > 100)) { fprintf(f, "t=%d display: %.0f Hz\n", t, hz); hz_logged = (int)hz; }
            if (hz_hi >= 2 && !hz120_warned) { hz120_warned = 1;
              /* (0049) issue #75: VI-Patch v1.9.1 comes with "120 Hz" on by default and sets the screen to 120 Hz even with
               * 120 Hz off in the PS5 settings; the old notification said to change the PS5 and did not solve it */
              if (vi_on("120 Hz")) { fprintf(f, "  (VI-Patch 120 Hz is on)\n"); notify("LILFORKgen: VI-Patch's 120 Hz option is on. Turn it off in VI-Patch for smooth 60 FPS"); }
              else notify("LILFORKgen: your PS5 outputs 120 Hz. Set video output to 60 Hz for smooth 60 FPS"); }
          }
          vb0 = s.vbl_count; vt0 = t; vms0 = vms;
        } }
      if (t % 30 == 5 && s.pipe_kind >= 1 && g_lp->scr_wave) {    /* the game's scratch register (saved by the list) */
        uint32_t tr = 0xdeadbeef; kernel_proc_copyout(pid, s.va + g_lp->off_mark + 0x100, &tr, 4);
        fprintf(f, "t=%d game TMPRING=%#x (ours=%#x)\n", t, tr, g_lp->scr_waves | ((g_lp->scr_wave >> 10) << 12));
      }
      if (t % 60) { if (s.stage < 0) break; lc = s.calls; lg = s.gen_frames; continue; }
#else
    for (int t = 0; t < DUR; t++) {
      sleep(1); RD(); ov_update(pid, &s);
      if (t == 10 || t == 25) pace_report(f, &s);
#endif
      fprintf(f, "t=%2d stage=%d calls/s=%lu generated/s=%lu words=%u skip(wait=%lu bad=%lu idx=%lu waiting=%lu rc=%#x)\n", t + 1, s.stage,
              s.calls - lc, s.gen_frames - lg, s.last_words, s.skip_space, s.skip_bad, s.skip_idx, s.skip_wait, s.wait_rc);
      lc = s.calls; lg = s.gen_frames;
      if (s.stage < 0) break;
    }
  }
  if (pad_rc == 0) { int r2 = write_code(pid, MH_PAD_GOT, &pad_orig, 8); fprintf(f, "controller hook returned rc=%d\n", r2); }
  if (rate_rc == 0) { uint32_t z0 = 0; kernel_proc_copyin(pid, &z0, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, rate_hooked), 4);   /* (0020) */
    int r3 = write_code(pid, MH_RATE_GOT, &rate_orig, 8); fprintf(f, "game flip rate returned rc=%d\n", r3); }
  SETI(req_stop, 1);
  /* (0071) rest mode: the notice arrives ~130 ms before the PS5 freezes the game. The stop request above applies from the next frame
   * (back to 30 Hz, stops sending our lists); the rest (releasing the memory) the game only finishes after waking up. With the
   * game frozen the wait does not count: waits for it to come back instead of ripping out the hook in the middle of the stop */
  for (i = 0; i < 50; i++) { usleep(100000); RD(); if (s.stage == 9 || s.stage == -1 || s.stage == -2 || s.stage == -4) break;
    if (g_rest_stop) { int gs = game_state(pid); if (gs == 2) break; if (gs == 1) { i--; continue; } } }
  fprintf(f, "flip rate: 60Hz rc=%#x  back to 30Hz rc=%#x\n", s.rc_rate, s.rc_rate_back);
  fprintf(f, "stopped: stage=%d munmap=%#x release=%#x generated=%lu\n", s.stage, s.rc_munmap, s.rc_release, s.gen_frames);
  int urc = write_code(pid, HOOK, ORIG, 5);
  kernel_proc_copyout(pid, HOOK, cur, 5);
  fprintf(f, "uninstalled rc=%d original=%d\n", urc, !memcmp(cur, ORIG, 5));
  fclose(f);
#ifdef AUTO
  if (g_rest_stop) { FILE *rp = fopen("/data/lfg/repouso_parou", "w"); if (rp) fclose(rp); return 0; }   /* (0070) the launcher notifies on wake-up */
  usleep(1500000);
  if (!game_gone(pid) && find_game() == pid) { char m[200]; snprintf(m, sizeof m, "LILFORKgen: 60 FPS stopped%s. The game keeps running at 30 FPS", g_why); notify(m); }   /* (0042) era "MihawkGen OFF" */
#else
  notify(MODE == 1 ? "LILFORKgen: MihawkGen snapshot ready" : "LILFORKgen: MihawkGen OFF");
#endif
  return 0;
}
