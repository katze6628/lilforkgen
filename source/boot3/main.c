/* LILFORKgen boot3 - at game launch: 3rd display buffer (hooks the registration of the game's display buffers,
 * adding one of ours to the same set) + shrinks the game's memory at launch, so that free
 * direct memory is left (for the frame gen). Does not change files: only the process memory.
 *
 * Flow: run with the game CLOSED -> wait for the game to open (up to 10 min) -> freeze the process
 * (SIGSTOP) -> check the original bytes and that the heap is not created yet -> swap
 * 0x2d80 pages (728 MB) for HEAP_PAGES -> unfreeze. Log in /data/lfg/LFG_LOG.txt (0036: one log)
 * Based on the addresses published by an FPS unlocker for PS5 (base_highres). */
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <unistd.h>
#include <time.h>
#include <ps5/kernel.h>
#include "../shared/lpz_notify.h"
#include "../shared/tv_res.h"   /* (06/12) Output resolution: Auto (TV resolution from the system log) */
#include "../shared/power_state.h"   /* (0070) rest mode: do not scan the process list while the PS5 is suspending */
#ifdef FOUR_BUF
#include "cave4.h"   /* Private version: 3rd and 4th buffer (extra frame when the game is late) */
#else
#include "cave.h"
#include "../shared/vi_guard.h"   /* (0038) living together with VI-Patch (from Kuri - LPZ): VI-Patch has priority */
#include "../shared/ehcave.h"    /* (0038) the 3rd buffer routine lives at the end of the game's .eh_frame (from Kuri - LPZ) */
static uint64_t g_cave_va;
#endif
typedef struct { uint32_t app_id; uint64_t u1; uint32_t app_type; char title_id[10]; char u2[0x3c]; } app_info_t;
int sceKernelGetAppInfo(pid_t pid, app_info_t *info);
/* (0042) failure notification with a reason: marker so the launcher does not repeat a generic message */
static void notify_fail(const char *msg);
static void notify(const char *msg) {
  lpz_notify(msg);
}
#define BASE            0x400000UL
#define HEAP_IMM        (BASE + 0x3e0fb70)   /* b8 50350000 (Pro) bb 802d0000 (base) */
#define HEAP_CREATED    (BASE + 0xe3d1f20)   /* qword: heap pages, 0 until it is created */
#define HEAP_PAGES_STOCK 0x2d80u             /* 728 MB in 64 KB pages */
#ifdef FOUR_BUF
#define POOL_CUT         0xA000000ULL        /* 160 MB: 2 display buffers (64) + frame gen (94) */
#else
#define POOL_CUT         0x8000000ULL        /* 128 MB tirados do pool principal */
#endif
static const uint8_t STOCK[10] = {0xb8, 0x50, 0x35, 0x00, 0x00, 0xbb, 0x80, 0x2d, 0x00, 0x00};

static FILE *g_log;
static long ms_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

static pid_t find_game(void) {
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0}; size_t sz = 0; pid_t found = -1;
  if (sysctl(mib, 4, NULL, &sz, NULL, 0)) return -1;
  sz += 16 * 1024;
  void *buf = malloc(sz); if (!buf) return -1;
  if (sysctl(mib, 4, buf, &sz, NULL, 0)) { free(buf); return -1; }
  for (char *p = buf; p < (char *)buf + sz;) { struct kinfo_proc *ki = (struct kinfo_proc *)p; if (ki->ki_structsize <= 0) break; p += ki->ki_structsize;
    if (strcmp(ki->ki_comm, "eboot.bin")) continue;
    app_info_t ai; memset(&ai, 0, sizeof ai);
    if (!sceKernelGetAppInfo(ki->ki_pid, &ai) && strstr(ai.title_id, "38500")) { found = ki->ki_pid; break; } }
  free(buf); return found;
}
#include <errno.h>
#ifndef P_WEXIT
#define P_WEXIT 0x02000   /* sys/proc.h: saindo */
#endif
#ifndef SZOMB
#define SZOMB 5           /* sys/proc.h: zumbi */
#endif
static int game_leaving(pid_t pid) {   /* (0007/0008) the game is closing or has closed: do not touch it */
  if (pid <= 0) return 0;
  static union { struct kinfo_proc ki; char raw[4096]; } u; size_t sz = sizeof u;
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, pid};
  if (sysctl(mib, 4, &u, &sz, NULL, 0)) return errno == ESRCH;
  if (sz < __builtin_offsetof(struct kinfo_proc, ki_stat) + 1) return 0;
  return (u.ki.ki_flag & P_WEXIT) || u.ki.ki_stat == SZOMB;
}
static int lpz_copyin(pid_t pid, const void *b, intptr_t a, size_t n) { return game_leaving(pid) ? -1 : kernel_proc_copyin(pid, b, a, n); }
static int lpz_copyout(pid_t pid, intptr_t a, void *b, size_t n) { return game_leaving(pid) ? -1 : kernel_proc_copyout(pid, a, b, n); }
#define kernel_proc_copyin lpz_copyin
#define kernel_proc_copyout lpz_copyout
static int write_code(pid_t pid, intptr_t addr, const void *buf, size_t len) {
  if (!kernel_proc_copyin(pid, buf, addr, len)) return 0;
  intptr_t pg = addr & ~0x3fffL; size_t n = ((addr + len + 0x3fff) & ~0x3fffL) - pg;
  int old = kernel_get_vmem_protection(pid, pg, n);
  if (kernel_mprotect(pid, pg, n, PROT_READ | PROT_WRITE | PROT_EXEC)) return -1;
  int rc = kernel_proc_copyin(pid, buf, addr, len);
  kernel_mprotect(pid, pg, n, old);
  return rc;
}
static const uint32_t POOL_RVAS[10] = {0xc7a3e1u, 0xc7a627u, 0x148f3b7u, 0x64a230eu, 0x67a2cf2u,
                                       0x8480de4u, 0x84811d7u, 0x85443a4u, 0x8b032ecu, 0x8b03968u};
static const uint64_t POOL_STOCK = 0x185c00000ULL;
/* ---- NATIVE 1440p (port of thegl0w's fork, commits bac1bdd, 64df9e6, ee4afc5, 928b7ba).
 * "saida=1440" in the config turns it on; "nativo=0" keeps only the 1440p swapchain (4K screen). All with the game frozen, right after the
 * 3rd buffer hook, before ApplySettings. Every byte is checked first; a write that fails is undone.
 *  - output: the 3 width/height reads of CSettingsManager::ApplySettings become 2560x1440 immediates (sites published
 *    by HSgod, output_res; the bytes are thegl0w's). Render size callback: only without native ("saida_cb").
 *  - native: the constant 0x9aaacc0 = {3840,2160,60,1} of the video mode table (0xe3bd480) and the entries already filled
 *    from it (SDR 0xe3bd4ac, HDR 0xe3bd504) become 2560x1440: the whole game sees a 1440p screen (like on a 1080p TV).
 *    Console (thegl0w, exp1440-f): scale 1.0 ran 271 s stable; without the table it crashed in 6-7 s.
 *  - viewports/HUD ("ui_1440=0" leaves them as they are; thegl0w's true-1440p v0.3.0, patches 4 and 5): the 12 vmovsd of the
 *    screen size pair 0xe7bbaa4 read the constant instead (only the rel32: small loading screen); the UI made in 4K:
 *    GetWidth/GetHeight of the UI screen = 3840/2160, the root layout at 3840x2160, and the root measure reads the game's own
 *    2/3 (0x9c7b9ec) instead of 1.0.
 * Living together with VI-Patch: of its options, only the resolution ones (1080p, 720p) touch a byte of ours here (the TAA2U
 * scale); with one of them on, the whole 1440p part is left out (log). */
static int g_saida, g_nativo;   /* 1440 ou 1080 / 1 quando aplicados */
static int read_cfg(const char *key, int def) {
  int v = def; size_t n = strlen(key); FILE *c = fopen("/data/lfg/config.txt", "r");
  if (c) { char l[128]; while (fgets(l, sizeof l, c)) if (!strncmp(l, key, n) && l[n] == '=') v = atoi(l + n + 1); fclose(c); }
  return v;
}
/* (06/12) HDR at game launch. The PS5 "HDR" option (Screen and video > Video output) is key 0x0a150000 of the system
 * registry: 1 = off, 0 = automatic (found on a console by comparing the whole registry with HDR on and off;
 * only this one changed). Off = SDR for sure. Automatic = HDR if the TV accepts it: what the last session saw counts
 * (/data/lfg/tela_hdr, "hdr key", written by the injector) if it had the same key; otherwise it counts as HDR.
 * The registry is read through libSceRegMgr (-lSceRegMgr in the build; loading it at runtime with dlsym by name did not find the function). */
int sceRegMgrGetInt(uint32_t key, int *val);
static int read_reg_hdr(void) {   /* key value (0/1/...) or -1 if not read */
  int v = -1; return sceRegMgrGetInt(0x0a150000u, &v) == 0 ? v : -1;
}
static int read_tela_hdr(void) {   /* 1 = HDR, 0 = SDR, -1 = nao sabe */
  int reg = read_reg_hdr(), h = -1, r = -2;
  FILE *c = fopen("/data/lfg/tela_hdr", "r"); if (c) { if (fscanf(c, "%d %d", &h, &r) < 1) h = -1; fclose(c); }
  FILE *w = fopen("/data/lfg/tela_reg", "w"); if (w) { fprintf(w, "%d\n", reg); fclose(w); }   /* the injector adds it to tela_hdr */
  int v = reg == 1 ? 0 : reg >= 0 ? (r == reg && h >= 0 ? h : 1) : h;
  fprintf(g_log, "HDR at game start: PS5 setting %s (key %d), last session %s -> %s\n", reg == 1 ? "off" : reg >= 0 ? "automatic" : "not read",
          reg, h == 1 ? "HDR" : h == 0 ? "SDR" : "?", v == 1 ? "HDR" : v == 0 ? "SDR" : "unknown");
  return v;
}
static int modetab_check(pid_t pid, int filled[2]) {   /* 0 = original (pode aplicar), <0 = bytes desconhecidos: nao mexe */
  static const uint8_t K4[16] = {0x00, 0x0f, 0, 0, 0x70, 0x08, 0, 0, 0x3c, 0, 0, 0, 0x01, 0, 0, 0};   /* {3840,2160,60,1} */
  static const uint32_t ENT[2] = {0xe3bd4acu, 0xe3bd504u};
  uint8_t k[16]; uint32_t t[4];
  if (kernel_proc_copyout(pid, BASE + 0x9aaacc0, k, 16) || memcmp(k, K4, 16)) return -1;
  for (int i = 0; i < 2; i++) {   /* each entry: all zero (initializer has not run yet) or exactly the 4K one */
    if (kernel_proc_copyout(pid, BASE + ENT[i], t, 16)) return -2;
    filled[i] = !memcmp(t, K4, 16);
    if (!filled[i] && (t[0] | t[1] | t[2] | t[3])) return -3;
  }
  return 0;
}
static int modetab_write(pid_t pid, const int filled[2], uint32_t w, uint32_t h) {
  static const uint32_t SITE[3] = {0x9aaacc0u, 0xe3bd4acu, 0xe3bd504u};
  for (int i = 0; i < 3; i++) {
    if (i && !filled[i - 1]) continue;
    uint32_t wh[2] = {w, h}, chk[2];
    if (write_code(pid, BASE + SITE[i], wh, 8) || kernel_proc_copyout(pid, BASE + SITE[i], chk, 8) || chk[0] != w || chk[1] != h) {
      static const uint32_t K4WH[2] = {3840, 2160};   /* undo: half-written table and the spare 1080p of test d */
      for (int j = 0; j <= i; j++) if (!j || filled[j - 1]) write_code(pid, BASE + SITE[j], K4WH, 8);
      return -1 - i;
    }
  }
  return 0;
}
static const struct { uint32_t rva; uint8_t op[4]; uint32_t old, neu; } VP[12] = {
  {0x44a3343u, {0xc5,0xfb,0x10,0x05}, 0x0a318759u, 0x05607975u}, {0x44a3552u, {0xc5,0xfb,0x10,0x05}, 0x0a31854au, 0x05607766u},
  {0x44a3768u, {0xc5,0xfb,0x10,0x05}, 0x0a318334u, 0x05607550u}, {0x44a397eu, {0xc5,0xfb,0x10,0x05}, 0x0a31811eu, 0x0560733au},
  {0x44a3b94u, {0xc5,0xfb,0x10,0x05}, 0x0a317f08u, 0x05607124u}, {0x44a3daau, {0xc5,0xfb,0x10,0x05}, 0x0a317cf2u, 0x05606f0eu},
  {0x853ec26u, {0xc5,0xfb,0x10,0x0d}, 0x0627ce76u, 0x0156c092u}, {0x853ee73u, {0xc5,0xfb,0x10,0x0d}, 0x0627cc29u, 0x0156be45u},
  {0x853f0c0u, {0xc5,0xfb,0x10,0x0d}, 0x0627c9dcu, 0x0156bbf8u}, {0x853f30du, {0xc5,0xfb,0x10,0x0d}, 0x0627c78fu, 0x0156b9abu},
  {0x853f55au, {0xc5,0xfb,0x10,0x0d}, 0x0627c542u, 0x0156b75eu}, {0x853f7a7u, {0xc5,0xfb,0x10,0x0d}, 0x0627c2f5u, 0x0156b511u},
};
/* the UI sites (5a getters, 5b root layout, 5c rel32 of the scale) */
static const struct fix_ui { uint32_t rva; uint8_t len, old[9], neu[9]; } UI5[7] = {
  {0x1963f30u, 6, {0x8b, 0x05, 0x2a, 0xa3, 0x3e, 0x0b}, {0xb8, 0x00, 0x0f, 0x00, 0x00, 0xc3}},               /* mov eax,3840; ret */
  {0x1963f40u, 6, {0x8b, 0x05, 0x1e, 0xa3, 0x3e, 0x0b}, {0xb8, 0x70, 0x08, 0x00, 0x00, 0xc3}},               /* mov eax,2160; ret */
  {0x1c8ac97u, 7, {0x44, 0x8b, 0x2d, 0xc2, 0x35, 0x0c, 0x0b}, {0x41, 0xbd, 0x00, 0x0f, 0x00, 0x00, 0x90}},   /* mov r13d,3840 */
  {0x1c8acb2u, 6, {0x8b, 0x05, 0xac, 0x35, 0x0c, 0x0b},       {0xb8, 0x70, 0x08, 0x00, 0x00, 0x90}},         /* mov eax,2160 */
  {0x1c8b12au, 7, {0x44, 0x8b, 0x25, 0x2f, 0x31, 0x0c, 0x0b}, {0x41, 0xbc, 0x00, 0x0f, 0x00, 0x00, 0x90}},   /* mov r12d,3840 */
  {0x1c8b145u, 6, {0x8b, 0x05, 0x19, 0x31, 0x0c, 0x0b},       {0xb8, 0x70, 0x08, 0x00, 0x00, 0x90}},         /* mov eax,2160 */
  {0x1c8a400u, 9, {0xc4, 0xe2, 0x79, 0x18, 0x05, 0xd3, 0xfe, 0xfe, 0x07}, {0xc4, 0xe2, 0x79, 0x18, 0x05, 0xe3, 0x15, 0xff, 0x07}},   /* vbroadcastss [1.0] -> [2/3] (1080p: ui_write troca o rel32) */
};
/* (1080p) the same HUD scale for a 1920x1080 output: 0.5 = 1920/3840, the game's own 0.5f constant at 0x9aaa210
 * (checked in the eboot: 00 00 00 3f); rel32 of the vbroadcastss (end 0x1c8a409) = 0x07e1fe07 */
static const uint8_t UI_HALF[9] = {0xc4, 0xe2, 0x79, 0x18, 0x05, 0x07, 0xfe, 0xe1, 0x07};
static int g_ui_out;   /* 1440 ou 1080: qual escala o ui_write escreve */
static const uint8_t *ui_neu(int j) { return j == 6 && g_ui_out == 1080 ? UI_HALF : UI5[j].neu; }
static int ui_check(pid_t pid) {   /* 0 = tudo original */
  uint8_t cur[9]; uint32_t rel, k23 = 0, kh = 0;
  for (int i = 0; i < 12; i++)
    if (kernel_proc_copyout(pid, BASE + VP[i].rva, cur, 8) || memcmp(cur, VP[i].op, 4) || (memcpy(&rel, cur + 4, 4), rel != VP[i].old)) return -1 - i;
  for (int i = 0; i < 7; i++)
    if (kernel_proc_copyout(pid, BASE + UI5[i].rva, cur, UI5[i].len) || memcmp(cur, UI5[i].old, UI5[i].len)) return -20 - i;
  if (kernel_proc_copyout(pid, BASE + 0x9c7b9ecu, &k23, 4) || k23 != 0x3f2aaaabu) return -30;   /* the game's 2/3 */
  if (g_ui_out == 1080 && (kernel_proc_copyout(pid, BASE + 0x9aaa210u, &kh, 4) || kh != 0x3f000000u)) return -31;   /* the game's 0.5 */
  return 0;
}
static int ui_write(pid_t pid) {
  int i, j, rc = 0; uint8_t chk[9];
  for (i = 0; i < 12 && !rc; i++)
    if (write_code(pid, BASE + VP[i].rva + 4, &VP[i].neu, 4) || kernel_proc_copyout(pid, BASE + VP[i].rva + 4, chk, 4) || memcmp(chk, &VP[i].neu, 4)) rc = -1 - i;
  for (j = 0; j < 7 && !rc; j++)
    if (write_code(pid, BASE + UI5[j].rva, ui_neu(j), UI5[j].len) || kernel_proc_copyout(pid, BASE + UI5[j].rva, chk, UI5[j].len) || memcmp(chk, ui_neu(j), UI5[j].len)) rc = -20 - j;
  if (rc) {   /* undoes everything that was tried (including what failed) */
    for (int q = 0; q < i; q++) write_code(pid, BASE + VP[q].rva + 4, &VP[q].old, 4);
    for (int q = 0; q < j; q++) write_code(pid, BASE + UI5[q].rva, UI5[q].old, UI5[q].len);
  }
  return rc;
}
/* (1080p) out = 1440 or 1080. 1080p is always native (mode table + HUD): without it the scene would follow the 4K size
 * (2304x1296), larger than the output, and the frame gen would refuse. Returns out = applied, 0 = stayed 4K */
static int apply_saida(pid_t pid, int out) {   /* frozen, before the swapchain exists */
  static const uint32_t OUT_RVA[3] = {0x3f73db4u, 0x3f73dc9u, 0x3f73dd7u};   /* mov eax,[rbx+0xe10] / mov eax,[rbx+0xe14] / mov ecx,[rbx+0xe14] */
  static const uint8_t OUT_ORIG[3][6] = {{0x8b, 0x83, 0x10, 0x0e, 0, 0}, {0x8b, 0x83, 0x14, 0x0e, 0, 0}, {0x8b, 0x8b, 0x14, 0x0e, 0, 0}};
  static const uint8_t S1[6] = {0x8b, 0x88, 0x08, 0x06, 0, 0}, S2[6] = {0x8b, 0x90, 0x0c, 0x06, 0, 0};   /* render size callback */
  static const uint8_t C1[7] = {0x0f, 0x45, 0x88, 0xf0, 0x05, 0, 0}, C2[7] = {0x0f, 0x45, 0x90, 0xf4, 0x05, 0, 0};
  static const uint8_t NOP7[7] = {0x0f, 0x1f, 0x80, 0, 0, 0, 0};
  const uint32_t w = out == 1080 ? 1920 : 2560, h = out == 1080 ? 1080 : 1440;
  int nat = out == 1080 || read_cfg("nativo", 1) != 0, filled[2] = {0, 0}, ui = read_cfg("ui_1440", 1) != 0;
  int hdr = read_tela_hdr();   /* (06/12) reads the PS5 registry right away: already on the 1st launch */
  /* (06/12) also applies with the PS5 sending 1080p to the screen: measured on a console (video output at 1080p, HDR), the game
   * draws its display buffers in 4K all the same (32 MB per frame) and the PS5 scales down. In HDR there is no output smaller than 4K */
  if (out == 1080 && hdr == 1) {   /* (06/12) 1080p in HDR: the game's final screen is 4K anyway (as with 1440p) and 1080p
                                    * only runs with the mode table, which in HDR makes the menu and HUD small: stays 4K */
    fprintf(g_log, "1080p: HDR (final image is 4K): output stays 4K\n"); return 0; }
  if (out == 1440 && nat && hdr == 1) {
    /* (06/12) HDR: the game draws the final screen in 4K even with the native mode table (read on a console: the 32 MB of the display
     * buffers change every frame), so the TV gets 4K anyway. With the table, the game menu and HUD ended up in the corner
     * (drawn at 2560x1440 inside the 4K). In HDR the 1440p output stays without the table. /data/lfg/tela_hdr is
     * written by the injector every session (the game's screen format); switching SDR/HDR on the PS5 applies from the next session */
    nat = 0; fprintf(g_log, "native 1440p: HDR (final image is 4K): 1440p output without the video mode table\n");
  }
  g_ui_out = out;
  if (vi_on("1080p") || vi_on("720p")) {   /* they change TAA2U (the scene scale): 1440p/1080p cannot live with them */
    fprintf(g_log, "%dp: VI-Patch %s option is on (changes the same scale): not applied, output stays 4K\n", out, vi_on("1080p") ? "1080p" : "720p"); return 0; }
  for (int i = 0; i < 3; i++) {
    uint8_t c6[6]; if (kernel_proc_copyout(pid, BASE + OUT_RVA[i], c6, 6) || memcmp(c6, OUT_ORIG[i], 6)) {
      /* (LILFORKgen) say who: the same mov-immediate that LPZ writes means another LPZ/LILFORKgen copy already patched it */
      int lpz = (c6[0] == 0xb8 || c6[0] == 0xb9) && c6[5] == 0x90;
      fprintf(g_log, "output %dp: location %d differs (%02x %02x %02x %02x %02x %02x: %s), output stays 4K\n", out, i,
              c6[0], c6[1], c6[2], c6[3], c6[4], c6[5], lpz ? "already patched by LPZ Framegen or another LILFORKgen" : "changed by another patch");
      notify(lpz ? "LILFORKgen: LPZ Framegen already changed the resolution. Remove lpz_framegen.elf from autoload and restart the PS5"
                 : "LILFORKgen: another patch already changed the game resolution (VI-Patch?). Turn it off and restart the game");
      return 0; }
  }
  if (nat) { int rc = modetab_check(pid, filled);
    if (rc && out == 1080) { fprintf(g_log, "1080p: video mode table differs (rc=%d), output stays 4K\n", rc); return 0; }
    if (rc) { fprintf(g_log, "native 1440p: video mode table differs (rc=%d), 1440p output without it\n", rc); nat = 0; } }
  if (nat && ui) { int rc = ui_check(pid);
    if (rc) { fprintf(g_log, "native %dp: viewports/HUD bytes differ (rc=%d): left as they are\n", out, rc); ui = 0; } }
  int cb = read_cfg("saida_cb", nat ? 0 : 1) != 0;   /* native (as in test f): the callback stays as it is */
  if (cb) {
    uint8_t a[6], b[6], c[7], d[7];
    if (kernel_proc_copyout(pid, BASE + 0x64fe33f, a, 6) || kernel_proc_copyout(pid, BASE + 0x64fe352, b, 6) ||
        kernel_proc_copyout(pid, BASE + 0x64fe368, c, 7) || kernel_proc_copyout(pid, BASE + 0x64fe375, d, 7) ||
        memcmp(a, S1, 6) || memcmp(b, S2, 6) || memcmp(c, C1, 7) || memcmp(d, C2, 7)) { fprintf(g_log, "output %dp: callback differs, left as it is\n", out); cb = 0; }
  }
  for (int i = 0; i < 3; i++) {
    uint32_t v = i == 0 ? w : h; uint8_t p[6] = {(uint8_t)(i == 2 ? 0xb9 : 0xb8), 0, 0, 0, 0, 0x90}; memcpy(p + 1, &v, 4);
    if (write_code(pid, BASE + OUT_RVA[i], p, 6)) {   /* a half-done write would leave width and height mixed up: undo */
      for (int j = 0; j < i; j++) write_code(pid, BASE + OUT_RVA[j], OUT_ORIG[j], 6);
      fprintf(g_log, "output %dp: write %d failed, output stays 4K\n", out, i); return 0;
    }
  }
  if (nat) {   /* after the output sites (a table that fails leaves test c: 1440p output, 4K screen) */
    int rc = modetab_write(pid, filled, w, h);
    if (rc && out == 1080) {   /* 1080p without the table does not run (the scene would be larger than the output): output back to 4K */
      for (int j = 0; j < 3; j++) write_code(pid, BASE + OUT_RVA[j], OUT_ORIG[j], 6);
      fprintf(g_log, "1080p: video mode table write failed (rc=%d), undone: output stays 4K\n", rc); return 0; }
    if (rc) { fprintf(g_log, "native 1440p: video mode table write failed (rc=%d), undone: 1440p output without it\n", rc); nat = 0; }
    else fprintf(g_log, "native %dp: video mode table %ux%u (constant; already filled: SDR %s, HDR %s)\n",
                 out, w, h, filled[0] ? "yes" : "no", filled[1] ? "yes" : "no");
    g_nativo = nat;
    if (nat && ui) {   /* the viewports point at the constant: only after it says 2560x1440 */
      int r2 = ui_write(pid);
      if (r2) fprintf(g_log, "native %dp: viewports/HUD write failed (rc=%d), undone\n", out, r2);
      else fprintf(g_log, "native %dp: 12 screen viewports -> %ux%u, HUD/menus at 3840x2160 with scale %s\n", out, w, h, out == 1080 ? "1/2" : "2/3");
    } else if (nat) fprintf(g_log, "native %dp: viewports/HUD left as they are (ui_1440=0 or bytes differ)\n", out);
  }
  if (cb) {   /* mov ecx,[rax+0x608] / mov edx,[rax+0x60c] -> mov ecx,w / mov edx,h; the 2 "forced size" cmovne -> nop */
    uint8_t pa[6] = {0xb9, 0, 0, 0, 0, 0x90}, pb[6] = {0xba, 0, 0, 0, 0, 0x90}; memcpy(pa + 1, &w, 4); memcpy(pb + 1, &h, 4);
    int rc = write_code(pid, BASE + 0x64fe33f, pa, 6) | write_code(pid, BASE + 0x64fe352, pb, 6) |
             write_code(pid, BASE + 0x64fe368, NOP7, 7) | write_code(pid, BASE + 0x64fe375, NOP7, 7);
    fprintf(g_log, "output %dp: size callback rc=%d\n", out, rc);
  }
  fprintf(g_log, "output %dp: swapchain %ux%u, callback %s, %s\n", out, w, h, cb ? "set to the output size" : "as it was", g_nativo ? "native" : "4K display");
  return out;
}
/* (LILFORKgen) pre-check: BEFORE any write, the places that boot3 and the frame gen will change must have
 * exactly the bytes of the supported version (PPSA38500 01.002.001/002). Before, the pool could be written and only then the
 * registration call (CAVE_HOOK) refused, leaving the game half changed. Now: everything matches or nothing is written. */
static int game_fingerprint_ok(pid_t pid) {
  static const uint8_t HOOK_ORIG[5] = {0xe8, 0xd0, 0x70, 0xa4, 0x00};   /* frame gen hook (mihawk/main.c ORIG at BASE+0x852213b) */
  uint8_t b[8];
  for (int i = 0; i < 10; i++) { uint64_t v = 0;
    if (kernel_proc_copyout(pid, BASE + POOL_RVAS[i], &v, 8) || v != POOL_STOCK) { fprintf(g_log, "check: pool location %d = %#lx\n", i, v); return 0; } }
  if (kernel_proc_copyout(pid, CAVE_HOOK, b, 5) || memcmp(b, CAVE_ORIG, 5)) { fprintf(g_log, "check: registration call differs\n"); return 0; }
  if (kernel_proc_copyout(pid, BASE + 0x852213b, b, 5) || memcmp(b, HOOK_ORIG, 5)) { fprintf(g_log, "check: frame gen hook location differs\n"); return 0; }
  return 1;
}
/* with the process frozen: 1 = applied, 0 = not loaded yet (try again), <0 = give up */
static int try_patch(pid_t pid) {
  uint8_t cur[10]; uint64_t created = 0;
  if (kernel_proc_copyout(pid, HEAP_IMM, cur, sizeof cur)) return 0;      /* eboot ainda nao mapeado */
  if (cur[0] == 0 && cur[5] == 0) return 0;
  if (memcmp(cur, STOCK, 10)) {
    fprintf(g_log, "heap bytes differ: "); for (int i = 0; i < 10; i++) fprintf(g_log, "%02x", cur[i]);
    fprintf(g_log, "\n"); return -1;
  }
  if (kernel_proc_copyout(pid, HEAP_CREATED, &created, 8)) return 0;
  if (created) { fprintf(g_log, "too late: heap already created (%lu pages)\n", created); return -2; }
  if (!game_fingerprint_ok(pid)) {   /* (LILFORKgen) different game version or another patch: nothing written */
    fprintf(g_log, "pre-check failed: unsupported game version or another patch changed these locations. Nothing applied\n");
    notify_fail("LILFORKgen: 60 FPS off - this game version or another patch doesn't match. Nothing was changed, the game runs at 30 FPS"); return -10; }
  /* memory for the frame gen: taken from the game's MAIN POOL (streaming, 6236 MB), as the
   * unlocker does in base_highres; the render heap keeps its original size (higher resolution). */
  { uint8_t rec[0x80]; int used = 0;   /* (v1.2.1) the 3rd buffer registration must be free: another game patch using the area? do not touch anything */
    if (kernel_proc_copyout(pid, CAVE_STATE, rec, sizeof rec)) return 0;
    for (size_t i = 0; i < sizeof rec; i++) used |= rec[i];
    if (used) { fprintf(g_log, "3rd buffer registration (%#llx) in use by another patch: nothing applied\n", (unsigned long long)CAVE_STATE);
      notify_fail("LILFORKgen: 60 FPS off - another mod uses the memory LILFORKgen needs. The game runs at 30 FPS"); return -8; } }
  { const char *vc = vi_hard_conflict();   /* (0038) an enabled VI-Patch option uses the same memory: do not touch anything */
    if (vc) { fprintf(g_log, "VI-Patch \"%s\" is on: it uses the same memory as LILFORKgen; nothing applied (VI-Patch has priority)\n", vc);
      { char m[160]; snprintf(m, sizeof m, "LILFORKgen: 60 FPS off - turn off the VI-Patch option \"%s\" to use LILFORKgen", vc); notify_fail(m); } return -9; } }
  { static int eh_fails;   /* (0040) boot3 catches the game in the 1st millisecond: the module may not be fully in the list yet */
    uint64_t ehb = eh_cave_base(pid, eh_fails ? NULL : g_log);   /* (0038) outside VI-Patch's .text/bss caves */
    if ((!ehb || eh_make_exec(pid, ehb, NULL)) && ++eh_fails < 1500) return 0;   /* (0040) tenta de novo */
    if (eh_fails) fprintf(g_log, "eh-cave: %d attempt(s) until the area was ready\n", eh_fails);
    if (!ehb || eh_make_exec(pid, ehb, g_log)) { fprintf(g_log, "code area in .eh_frame not available: nothing applied\n");
      notify_fail("LILFORKgen: 60 FPS couldn't start. Restart the game to try again"); return -9; }
    g_cave_va = ehb + EH_CAVE3_OFF; }
  _Static_assert(sizeof CAVE_CODE <= EH_CAVE3_MAX, "rotina do 3o buffer grande demais");
  const uint64_t POOL_NEW = POOL_STOCK - POOL_CUT;
  for (int i = 0; i < 10; i++) {
    uint64_t v = 0; kernel_proc_copyout(pid, BASE + POOL_RVAS[i], &v, 8);
    if (v != POOL_STOCK) { fprintf(g_log, "pool: location %d differs (%#lx)\n", i, v); return -7; }
  }
  int rc = 0;
  for (int i = 0; i < 10 && !rc; i++) {
    rc = write_code(pid, BASE + POOL_RVAS[i], &POOL_NEW, 8);
    uint64_t v = 0; kernel_proc_copyout(pid, BASE + POOL_RVAS[i], &v, 8);
    if (v != POOL_NEW) rc = -1;
  }
  fprintf(g_log, "main pool: %lu -> %lu MB rc=%d (original render heap, %u MB)\n",
          POOL_STOCK >> 20, POOL_NEW >> 20, rc, HEAP_PAGES_STOCK / 16);
  if (rc != 0) return -3;
  /* 3rd buffer routine + swap of the registration call */
  uint8_t h[5]; kernel_proc_copyout(pid, CAVE_HOOK, h, 5);
  if (memcmp(h, CAVE_ORIG, 5)) { fprintf(g_log, "registration call differs: %02x%02x%02x%02x%02x\n", h[0], h[1], h[2], h[3], h[4]); return -5; }
  static const uint8_t zero[0x68];   /* (0037) up to +0x5f: the 2nd output entry saved by the routine; (0039) +0x60 memory type */
  kernel_proc_copyin(pid, zero, CAVE_STATE, sizeof zero);
  /* (0036) bit 0: 3rd buffer in HDR too. Always on: the option left the menu, but an hdr_mode=0 written by an old version
   * kept the frame gen out in HDR without the player being able to change it (fw 12.40, menu never opened) */
  uint32_t opts = 1u;
  kernel_proc_copyin(pid, &opts, CAVE_STATE + 0x24, 4);
  fprintf(g_log, "HDR: 3rd buffer in HDR too (always; hdr_mode in config ignored)\n");
  /* (0038) the routine first (checked byte by byte, the area stays executable); the hook only if it came out right */
  int32_t crel = (int32_t)(g_cave_va - (CAVE_HOOK + 5));
  uint8_t call[5] = {0xe8}; memcpy(call + 1, &crel, 4);
  int r1 = eh_write(pid, g_cave_va, CAVE_CODE, sizeof CAVE_CODE);
  int r2 = r1 ? -1 : write_code(pid, CAVE_HOOK, call, 5);
  uint8_t c2[5]; kernel_proc_copyout(pid, CAVE_HOOK, c2, 5);
  int ok = !r1 && !memcmp(c2, call, 5);
  fprintf(g_log, "3rd buffer: routine %#llx rc=%d hook rc=%d check=%d\n", (unsigned long long)g_cave_va, r1, r2, ok);
  { int so = read_cfg("saida", 1440);   /* (LILFORKgen) only 1440p and 1080p: without the key, old 4K (0) or Auto (-1) = 1440p */
    if (so != 1080 && so != 1440) { if (ok) fprintf(g_log, "saida=%d in config: LILFORKgen only has 1440p and 1080p, using 1440p\n", so); so = 1440; }
    if (ok && (so == 1440 || so == 1080)) g_saida = apply_saida(pid, so); }   /* (1440p) in the same freeze: before ApplySettings */
  return ok ? 1 : -6;
}
/* Game fixes taken from the FPS Unlocker (leomars32012-cyber) (PPSA38500 01.002.001), only the fixes:
 *  close_fix   - CE-108255-1 when closing the game: skips the synchronous SAVEDATAA00/SPACECHECK00.dat check
 * Each site is only written if it has the original bytes; if it is already fixed (by the unlocker),
 * it stays as it is. A group with unknown or mixed bytes: not touched. */
struct fix_site { uint32_t rva; uint8_t len; uint8_t orig[20], patch[20]; };
static const struct fix_site CLOSE_FIX[] = {
  {0x65742c0u, 7, {0x48,0x8d,0x9d,0x54,0xfe,0xff,0xff}, {0x31,0xdb,0xe9,0x49,0x04,0x00,0x00}},   /* lea rbx,[rbp-0x1ac] -> xor ebx,ebx; jmp */
};
#ifdef LPZ_SKIP_INTRO
/* (0028, test build only: -DLPZ_SKIP_INTRO) skips the Rockstar logo video at launch. "Skip intro logos" from
 * VI-Patch (ZiZc3, github.com/ZiZc3/VI-Patch), same bytes. Originals checked in eboot 01.002.001: 9 free bytes
 * (int3) and the jmp the routine then uses; if another patch already applied it, it stays as it is. */
static const struct fix_site INTRO_FIX[] = {
  {0x4477f43u, 9, {0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc}, {0xc7,0x47,0x08,0x01,0x00,0x00,0x00,0xeb,0x0f}},
  {0x4477f50u, 16, {0xe9,0x4b,0xe8,0xff,0xff,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc},
                   {0x81,0x7f,0x04,0xa4,0x5f,0x0e,0x05,0x75,0x02,0xeb,0xe8,0xe9,0x40,0xe8,0xff,0xff}},
};
#endif
/* graphics for the frame gen (game 01.002.001 addresses; only applied if the original matches):
 *   motion blur off (the blur ruins the generated frame), lighter shadows and volumetrics (GPU headroom
 *   so the frame gen keeps the game at 30 FPS). Found and published by the FPS Unlocker (leomars32012-cyber). */
static const struct fix_site MB_FIX[] = {
  {0x4067792u, 6, {0x8a,0x80,0x28,0x05,0x00,0x00}, {0x30,0xc0,0x90,0x90,0x90,0x90}},   /* motion blur: mov al,[rax+0x528] -> xor al,al */
  {0x64bbf36u, 6, {0x8a,0x80,0x28,0x05,0x00,0x00}, {0x30,0xc0,0x90,0x90,0x90,0x90}},   /* motion blur (2o) */
};
/* (LILFORKgen) lighter shadows and volumetrics, always applied (GPU headroom for the frame gen); not in the menu */
static const struct fix_site GFX_FIX[] = {
  {0x3f74417u, 6, {0x8b,0x83,0x64,0x0c,0x00,0x00}, {0xb8,0x01,0x00,0x00,0x00,0x90}},   /* sombras: mapa tier 1 (1280) */
  {0x3f741b9u, 6, {0x8b,0x83,0xa8,0x0d,0x00,0x00}, {0x31,0xc0,0x90,0x90,0x90,0x90}},   /* volumetricos (raymarch) tier 0 */
  {0x3f741c5u, 6, {0x8b,0x83,0xa4,0x0d,0x00,0x00}, {0x31,0xc0,0x90,0x90,0x90,0x90}},   /* volumetricos (luz) tier 0 */
};
/* internal resolution: TAA2U::Update() becomes a "fixed scale" (18 bytes): mov eax,<scale>; mov [rdi+0x90],eax;
 * mov [rdi+0x94],eax; ret. The frame gen was made for 60% (2304x1296 on a 4K output). */
static struct fix_site g_res_fix = {0x62eadc0u, 18,
  {0xc4,0xe2,0x79,0x18,0x05,0x23,0x0c,0x99,0x03,0xc5,0xf8,0x13,0x87,0x90,0x00,0x00,0x00,0xc3}, {0}};
static int read_res_pct(void) {   /* "res_pct=" in the config (menu: Render resolution); default 60 */
  int v = 60; FILE *c = fopen("/data/lfg/config.txt", "r");
  if (c) { char l[128]; while (fgets(l, sizeof l, c)) if (!strncmp(l, "res_pct=", 8)) v = atoi(l + 8); fclose(c); }
  return v >= 50 && v <= 60 ? v : 60;   /* (v1.2.1) above 60% the game crashes at launch: an old value (65/67%) becomes 60 */
}
static void build_res_fix(int pct) {
  float f = pct / 100.0f; uint32_t b; memcpy(&b, &f, 4);
  static const uint8_t tail[13] = {0x89,0x87,0x90,0x00,0x00,0x00, 0x89,0x87,0x94,0x00,0x00,0x00, 0xc3};
  g_res_fix.patch[0] = 0xb8; memcpy(g_res_fix.patch + 1, &b, 4); memcpy(g_res_fix.patch + 5, tail, 13);
}
static void apply_fix_group(pid_t pid, const struct fix_site *s, int n, const char *name) {
  int orig = 1, done = 1; uint8_t cur[sizeof s->orig];   /* same size as the stored bytes (was 10: the 18-byte one overflowed) */
  for (int i = 0; i < n; i++) {
    if (s[i].len > sizeof cur) { fprintf(g_log, "%s: invalid size\n", name); return; }
    if (kernel_proc_copyout(pid, BASE + s[i].rva, cur, s[i].len)) { fprintf(g_log, "%s: read failed\n", name); return; }
    if (memcmp(cur, s[i].orig, s[i].len)) orig = 0;
    if (memcmp(cur, s[i].patch, s[i].len)) done = 0;
  }
  if (done) { fprintf(g_log, "%s: already applied\n", name); return; }
  if (!orig) { fprintf(g_log, "%s: bytes differ from expected, not applied\n", name); return; }
  int rc = 0;
  for (int i = 0; i < n && !rc; i++) {
    rc = write_code(pid, BASE + s[i].rva, s[i].patch, s[i].len);
    if (!rc && (kernel_proc_copyout(pid, BASE + s[i].rva, cur, s[i].len) || memcmp(cur, s[i].patch, s[i].len))) rc = -1;
  }
  fprintf(g_log, "%s: applied rc=%d\n", name, rc);
}
static void notify_fail(const char *msg) { FILE *w = fopen("/data/lfg/boot3_avisou", "w"); if (w) fclose(w); notify(msg); }
/* (LILFORKgen) the original LPZ Framegen rewrites /data/lpz/auto.pid every 5 s while it runs (only read here). Checked about
 * once a second while waiting, so the game start itself is not slowed down. */
static int lpz_framegen_fresh(void) { struct stat st; return !stat("/data/lpz/auto.pid", &st) && time(NULL) - st.st_mtime < 15; }
int main(void) {
  mkdir("/data/lfg", 0777);
  g_log = fopen("/data/lfg/LFG_LOG.txt", "a"); if (!g_log) return 1;   /* (0036) one log */
  setvbuf(g_log, NULL, _IONBF, 0);
  fprintf(g_log, "----- boot3 (fixes at game start) -----\n");
  fprintf(g_log, "boot3: waiting for the game to start\n");
  /* (0058) started by the launcher (boot3_quieto marker) with the game already opening (reopened quickly): tries to catch it anyway; the
   * heap check ("too late") prevents touching a game that is already loaded */
  if (find_game() > 0 && access("/data/lfg/boot3_quieto", F_OK)) { fprintf(g_log, "the game is already running: close it and load again\n"); fclose(g_log); notify("LILFORKgen: close the game first, then load LILFORKgen"); return 1; }
  if (find_game() > 0) fprintf(g_log, "(0058) the game is already starting: trying to catch the start\n");
#ifndef WAIT_FOREVER
  /* (0035) started again by the launcher after the game closed (or after the 10 min): waits quietly */
  if (access("/data/lfg/boot3_quieto", F_OK)) notify("LILFORKgen: ready. Start the game");
  else { remove("/data/lfg/boot3_quieto"); fprintf(g_log, "(again, no notification)\n"); }
#endif
  long start = ms_now(); pid_t pid = -1;
#ifdef WAIT_FOREVER
  for (;;) { pid = find_game(); if (pid > 0) break; usleep(2000); }   /* automatic mode: waits for the game forever */
#else
  /* (0070) issue #96 (kernel panic on wake-up with the game CLOSED, only the launcher resident): the wait scanned the process list 1000 times
   * per second, also during rest mode. Now: with the PS5 suspending/suspended it does not scan (250 ms pause), and after
   * 30 s without the game it scans every 2 ms (the game takes seconds to reach the heap; 2 ms still catches it easily) */
  lpz_power_open(g_log);
  int lpz_seen = lpz_framegen_fresh(); long lpz_check = ms_now();
  while (ms_now() - start < 600000) {
    if (!lpz_power_ok()) { usleep(250000); continue; }
    if (ms_now() - lpz_check >= 1000) { lpz_seen = lpz_framegen_fresh(); lpz_check = ms_now(); }
    pid = find_game(); if (pid > 0) break; usleep(ms_now() - start < 30000 ? 1000 : 2000); }
  if (pid > 0 && lpz_seen) {
    fprintf(g_log, "LPZ Framegen is running too (/data/lpz/auto.pid is fresh): nothing applied\n"); fclose(g_log);
    notify_fail("LILFORKgen: LPZ Framegen is running too. Remove lpz_framegen.elf from autoload and restart the PS5. Nothing was changed");
    return 1; }
#endif
  if (pid <= 0) { fprintf(g_log, "the game did not start within 10 min (the launcher starts boot3 again)\n"); fclose(g_log); return 1; }   /* (0003) no notification: not an error */
  fprintf(g_log, "pid=%d found in %ld ms\n", pid, ms_now() - start);
  int r = 0, tries = 0;
  for (; tries < 5000; tries++) {                       /* up to ~5 s of attempts */
    if (game_leaving(pid)) { r = 0; break; }          /* (0008) the game closed in the middle */
    int frozen = !kill(pid, SIGSTOP);
    r = try_patch(pid);
    if (frozen) kill(pid, SIGCONT);
    if (r != 0) break;
    usleep(1000);
  }
  fprintf(g_log, "result=%d attempts=%d\n", r, tries);
  if (r != 0 && !game_leaving(pid)) { int frozen = !kill(pid, SIGSTOP);         /* game fixes (from the unlocker) */
    apply_fix_group(pid, CLOSE_FIX, 1, "close_fix (closing the game)");
#ifdef LPZ_SKIP_INTRO
    apply_fix_group(pid, INTRO_FIX, 2, "skip intro (test build)");
#endif
    apply_fix_group(pid, MB_FIX, 2, "motion blur");
    apply_fix_group(pid, GFX_FIX, 3, "lighter graphics (shadows, fog)");   /* (LILFORKgen) always on; weather and vignette are left to the game */
    int pct = read_res_pct();
    if (g_saida == 1080) {   /* (1080p, always native and SDR only) % of 1920x1080: the same render size as 4K would be Render
                              * resolution x 2 (60% = 2304x1296 > 1080p), so it stays 100% (1920x1080) unless res_1080 is set */
      /* (06/12) the TAA2U scale applies to the size of the game's display buffers (the max size function, 0x62eade0, multiplies by it). Measured on a console: SDR native 1080p, 50% = 960x540 targets (1920x1080 buffers); HDR, where the buffers are always 4K, 90% = 3456x1944 (HDR overflowed the video memory pool). That is why HDR does not use native (see apply_saida); with native (SDR only) the calculation is on the output. */
      int p = read_cfg("res_1080", -1); if (p < 50 || p > 100) { p = pct * 2; if (p > 100) p = 100; }
      fprintf(g_log, "render resolution (native 1080p): %d%% = %dx%d\n", p, 1920 * p / 100, 1080 * p / 100);
      build_res_fix(p); apply_fix_group(pid, &g_res_fix, 1, "render resolution (TAA2U)");
    } else if (g_saida == 1440) {   /* (1440p) the scene scale also goes through apply_fix_group (bytes checked, VI-Patch respected) */
      int p;
      if (g_nativo) {   /* native: res_1440 = % of the 2560x1440 output (50..100); without it, the same render size as 4K:
                         * Render resolution x 1.5 (60% = 2304x1296; thegl0w p29: 1.0 + frame gen left the game at 36.7 ms) */
        p = read_cfg("res_1440", -1); if (p < 50 || p > 100) { p = pct * 3 / 2; if (p > 100) p = 100; }   /* % of the output (see 1080p) */
        fprintf(g_log, "render resolution (native 1440p): %d%% = %dx%d\n", p, 2560 * p / 100, 1440 * p / 100);
      } else {          /* (06/12) only the 1440p swapchain (HDR or nativo=0): the game's final screen is 4K and the injector uses the 4K pipes,
                         * which want a scene of at most 2304x1296. The 4K Render resolution applies (res_1440 below 2/3 counts) */
        p = read_cfg("res_1440", -1);
        if (p < 50 || p >= 67) p = pct;
        fprintf(g_log, "render resolution (1440p output, 4K display): %d%% of 4K = %dx%d\n", p, 3840 * p / 100, 2160 * p / 100);
      }
      if (p) { build_res_fix(p); apply_fix_group(pid, &g_res_fix, 1, "render resolution (TAA2U)"); }
    } else {
    /* (0046) "1080p" in VI-Patch: before, the resolution was left to it, but the game stayed at 2560x1440 (the default, 1440p)
     * and the frame gen refused ("unexpected textures"; base PS5, fw 11.00). LILFORKgen has priority (user, 03/12): applies
     * its resolution (60% default) even with 1080p on; if VI-Patch already changed the same site, apply_fix_group
     * sees the different bytes and does not write (it is in the log). */
    if (vi_on("1080p")) fprintf(g_log, "render resolution: %d%% (VI-Patch 1080p is on: LILFORKgen has priority)\n", pct);
    else fprintf(g_log, "render resolution: %d%%\n", pct);
    build_res_fix(pct);
    apply_fix_group(pid, &g_res_fix, 1, "render resolution (TAA2U)");
    }
    if (frozen) kill(pid, SIGCONT); }
  fclose(g_log);
  if (r == 1 && g_saida == 1080) notify("LILFORKgen: game detected, 1080p output. 60 FPS turns on by itself after loading");
  else if (r == 1 && g_saida == 1440) notify(g_nativo ? "LILFORKgen: game detected, native 1440p. 60 FPS turns on by itself after loading"
                                                 : "LILFORKgen: game detected, 1440p output. 60 FPS turns on by itself after loading");
  else if (r == 1) notify("LILFORKgen: game detected. 60 FPS turns on by itself after loading - just play");   /* (0042) */
  else if (r == -2) notify_fail("LILFORKgen: game reopened too fast for 60 FPS. Close it, wait 2 s, open again");   /* (0059) */
  else if (r != 0 && r != -8 && r != -9) notify_fail("LILFORKgen: 60 FPS couldn't start. Restart the game to try again");   /* -8/-9 already notified; 0 = the game closed */
  return r == 1 ? 0 : 1;
}
