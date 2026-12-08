/* LILFORKgen launcher - runs the game's frame generation.
 * Starts boot3 (waits for the game to open and applies the heap + 3rd buffer at launch) and,
 * once the 3rd buffer is registered, starts the frame gen injector (on until the game closes).
 * One elf only: boot3 and the injector are embedded here (.incbin) and sent from memory to the local loader
 * (127.0.0.1:9021). Nothing has to stay in /data/lfg/bin. */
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
#include <signal.h>
#include <ps5/kernel.h>
#include "../shared/lpz_notify.h"
#include "../shared/pack_check.h"   /* (LILFORKgen) lossless.pack check before the game starts */
#include "../shared/power_state.h"   /* (0070) repouso */
typedef struct { uint32_t app_id; uint64_t u1; uint32_t app_type; char title_id[10]; char u2[0x3c]; } app_info_t;
int sceKernelGetAppInfo(pid_t pid, app_info_t *info);
#include "../shared/rest_trace.h"   /* (0071) rest mode trace, test builds only */
static void notify(const char *msg) {
  lpz_notify(msg);
}
static pid_t find_game(void) {
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0}; size_t sz = 0; pid_t found = -1;
  if (sysctl(mib, 4, NULL, &sz, NULL, 0)) return -1;
  void *buf = malloc(sz); if (!buf || sysctl(mib, 4, buf, &sz, NULL, 0)) return -1;
  for (char *p = buf; p < (char *)buf + sz;) { struct kinfo_proc *ki = (struct kinfo_proc *)p; p += ki->ki_structsize;
    app_info_t ai; memset(&ai, 0, sizeof ai);
    if (!sceKernelGetAppInfo(ki->ki_pid, &ai) && !strcmp(ki->ki_comm, "eboot.bin") && strstr(ai.title_id, "38500")) { found = ki->ki_pid; break; } }
  free(buf); return found;
}
static intptr_t sym(pid_t pid, const char *lib, const char *name) {
  uint32_t h = 0; if (kernel_dynlib_handle(pid, lib, &h)) return 0; return kernel_dynlib_dlsym(pid, h, name);
}
#define BASE 0x400000
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
static FILE *g_log;
static void logf2(const char *msg) { if (g_log) { fprintf(g_log, "[launcher] %s\n", msg); fflush(g_log); } }
/* the two embedded payloads (paths passed by the build: -DBOOT3_ELF / -DMIHAWK_ELF) */
#define STR2(x) #x
#define STR(x) STR2(x)
#define EMBED(name, file) __asm__(".section .rodata\n.balign 16\n.global " #name "\n" #name ":\n.incbin \"" file "\"\n" \
  ".global " #name "_end\n" #name "_end:\n.previous\n"); extern const unsigned char name[], name##_end[];
EMBED(elf_boot3, STR(BOOT3_ELF))
EMBED(elf_mihawk, STR(MIHAWK_ELF))
/* sends an ELF (from memory) to the local loader (elfldr) */
static int launch(const unsigned char *p, const unsigned char *end) {
  int s = socket(AF_INET, SOCK_STREAM, 0); if (s < 0) return -2;
  struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(9021); a.sin_addr.s_addr = htonl(0x7f000001);
  if (connect(s, (struct sockaddr *)&a, sizeof a)) { close(s); return -3; }
  int rc = 0;
  while (p < end) { size_t n = end - p > 65536 ? 65536 : (size_t)(end - p); ssize_t w = write(s, p, n); if (w <= 0) { rc = -4; break; } p += w; }
  close(s); return rc;
}
/* (0058) the loader (9021) sometimes refuses right away (seen on a console: "frame gen started rc=-3" and the game stayed at 30):
 * retries for up to `secs` seconds, as long as `pid` (if > 0) is still open */
static int launch_retry(const unsigned char *p, const unsigned char *end, int secs, pid_t pid) {
  int r = launch(p, end);
  for (int i = 0; r && i < secs * 2 && (pid <= 0 || find_game() == pid); i++) { usleep(500000); r = launch(p, end); }
  return r;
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
/* (0051) the game is suspended (rest mode): stat SSTOP or P_STOPPED, like the injector's game_state */
static int game_suspended(pid_t pid) {
  if (pid <= 0) return 0;
  static union { struct kinfo_proc ki; char raw[4096]; } u; size_t sz = sizeof u;
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, pid};
  if (sysctl(mib, 4, &u, &sz, NULL, 0)) return 0;
  if (sz < __builtin_offsetof(struct kinfo_proc, ki_stat) + 1) return 0;
  return u.ki.ki_stat == 4 /* SSTOP */ || (u.ki.ki_flag & (0x20000 | 0x40000 | 0x80000)) /* P_STOPPED */;
}
/* state of the 3rd buffer routine (boot3): 2 = ready, 3 = game in HDR (nothing added; frame gen does not run in HDR) */
static uint32_t third_buffer_state(pid_t pid) {
  if (game_leaving(pid)) return 0;   /* (0008) */
  uint32_t st = 0; kernel_proc_copyout(pid, BASE + 0xE7C6F80, &st, 4); return st;
}
/* is the unlocker (FPS Unlocker (leomars32012-cyber): FPS 30, resolution, shadows, volumetrics, motion blur, fixes) already running? */
static int unlocker_running(void) {
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0}; size_t sz = 0; int found = 0;
  if (sysctl(mib, 4, NULL, &sz, NULL, 0)) return 0;
  void *buf = malloc(sz); if (!buf || sysctl(mib, 4, buf, &sz, NULL, 0)) { free(buf); return 0; }
  for (char *p = buf; p < (char *)buf + sz;) { struct kinfo_proc *ki = (struct kinfo_proc *)p; p += ki->ki_structsize;
    if (strstr(ki->ki_comm, "gtavi_fps") || strstr(ki->ki_comm, "unlockfps")) { found = 1; break; } }
  free(buf); return found;
}
#include <time.h>
#include <sys/time.h>
#define NO_LSFG
#include "../mihawk/state.h"
#include "../mihawk/menu_logic.h"   /* the same menu as in the game, for the page */
#define WEB_IN_GAME 0
#include "../mihawk/web_menu.h"   /* (v1.2.1) http://<PS5 IP>:7979 with the game closed: writes to the config */
static void web_before(void) {
  settings_load(); g_has_lsfg = access("/data/lfg/lossless.pack", R_OK) == 0;
}
static void web_after(void) {
  g_modo_saved = g_set.modo; settings_save();
}
/* (v1.2.1) first run of a new version: old test/diagnostic files in /data/lfg change the behaviour
 * (no vsync, Guard stopped in HDR, recordings...) and a config from old versions can hold values that break things (65/67%,
 * "MihawkGen without Guard", test vector stage). Deletes the test files and writes the config again, already fixed. */
static void upgrade_clean(void) {
  char v[32] = ""; FILE *f = fopen("/data/lfg/version.txt", "r");
  if (f) { if (fgets(v, sizeof v, f)) v[strcspn(v, "\r\n")] = 0; fclose(f); }
  if (!strcmp(v, LPZ_VERSION)) return;
  static const char *const junk[] = {"/data/lfg/sem_vsync", "/data/lfg/hdr_sem_guard", "/data/lfg/quadro_extra", "/data/lfg/gravar",
    "/data/lfg/capturar", "/data/lfg/diag_texturas", "/data/lfg/ib_em_teste", "/data/lfg/modo_em_teste", "/data/lfg/update.txt"};
  int n = 0; for (size_t i = 0; i < sizeof junk / sizeof junk[0]; i++) if (!remove(junk[i])) n++;
  if (!access("/data/lfg/config.txt", F_OK)) {
    g_has_lsfg = access("/data/lfg/lossless.pack", R_OK) == 0;   /* (0067) without this, Lossless + Guard turned into MihawkGen on every new version */
    settings_load();                                   /* (already fixes: resolution up to 60%, mode without Guard -> default) */
    if (!strncmp(v, "v1.3.4", 6) && g_saida == -1) g_saida = 0;   /* (0068) Auto was the v1.3.4 default: back to 4K (map and phone
                                                                   * wrong at native 1080p/1440p, issue #98); whoever picks Auto later keeps it */
    g_ib = 0; g_vg_stage = 2; g_hdr_guard = 1; g_set.fluxo = 0;
    g_modo_saved = g_set.modo; g_fluxo_saved = 0; settings_save();
  }
  f = fopen("/data/lfg/version.txt", "w"); if (f) { fprintf(f, "%s\n", LPZ_VERSION); fclose(f); }
  char line[120]; snprintf(line, sizeof line, "updated from %s to %s: %d test files removed, config checked", v[0] ? v : "old version", LPZ_VERSION, n); logf2(line);
}
static int g_web_want = 1;   /* the port belongs to the injector while it runs */
/* (fix 0002, idea by thegl0w) one launcher at a time: the running launcher stamps /data/lfg/auto.pid with its pid,
 * the console boot time and the current time, every 5 s. A second launcher that finds a recent stamp (under 15 s) from
 * the same boot exits without touching anything. (Checking the process name does not work on the console.) */
static long boot_time(void) {
  int mib[2] = {CTL_KERN, KERN_BOOTTIME}; struct timeval tv; size_t sz = sizeof tv;
  return sysctl(mib, 2, &tv, &sz, NULL, 0) ? 0 : (long)tv.tv_sec;
}
static void heartbeat(void) {   /* at most every 5 s: a file of about 40 bytes */
  static long last; long now = (long)time(NULL); if (last && now - last < 5) return;
  if (!lpz_power_ok()) return;   /* (0070) PS5 going to rest / in rest (also with the game closed, issue #96): nothing on disk */
  /* (0051) issues #83/#90: with the game suspended (rest mode) nothing is written to disk; the stamp comes back when the game runs.
   * (A 2nd launcher can only be loaded with the console awake; an old stamp until then is normal) */
  { pid_t g = find_game(); if (g > 0 && game_suspended(g)) return; }
  last = now;
  FILE *pf = fopen("/data/lfg/auto.pid", "w"); if (pf) { fprintf(pf, "%d %ld %ld\n", getpid(), boot_time(), now); fclose(pf); }
}
/* (0042) boot3 already gave the reason (another mod, VI-Patch): the launcher does not repeat a generic message */
static int boot3_warned(void) { FILE *w = fopen("/data/lfg/boot3_avisou", "r"); if (!w) return 0; fclose(w); remove("/data/lfg/boot3_avisou"); return 1; }
static int another_launcher(void) {
  FILE *pf = fopen("/data/lfg/auto.pid", "r"); int op = 0; long ob = 0, ot = 0;
  if (pf) { if (fscanf(pf, "%d %ld %ld", &op, &ob, &ot) != 3) op = 0; fclose(pf); }
  long now = (long)time(NULL);
  if (op > 0 && op != getpid() && ob && ob == boot_time() && now - ot >= 0 && now - ot < 15) return 1;
  heartbeat(); return 0;
}
/* (LILFORKgen) the original LPZ Framegen stamps /data/lpz/auto.pid every 5 s while it runs (read only here, never written).
 * Both patching the same game at the same time leaves it half patched (seen on a console: 1440p swapchain with a 4K mode
 * table, frame gen refused), so LILFORKgen stops when it sees a fresh stamp. */
static int lpz_framegen_running(void) {
  FILE *pf = fopen("/data/lpz/auto.pid", "r"); int op = 0; long ob = 0, ot = 0;
  if (pf) { if (fscanf(pf, "%d %ld %ld", &op, &ob, &ot) != 3) op = 0; fclose(pf); }
  long now = (long)time(NULL);
  return op > 0 && op != getpid() && ob && ob == boot_time() && now - ot >= 0 && now - ot < 15;
}
#define LPZ_BOTH_MSG "LILFORKgen: LPZ Framegen is running too. Remove lpz_framegen.elf from autoload and restart the PS5. LILFORKgen stopped"
static void idle(int secs) {   /* waits while serving the page */
  time_t end = time(NULL) + secs;
  for (;;) { time_t now = time(NULL); heartbeat(); if (now >= end) return;
    if (!lpz_power_ok()) { if (g_web >= 0) web_close(); sleep(1); continue; }   /* (0070) repouso: porta 7979 fechada */
    if (g_web_want && g_web < 0) web_open();
    if (g_web >= 0) web_poll(1000); else sleep(1); }
}
int main(void) {
  mkdir("/data/lfg", 0777);
  /* (0002) before opening the log: auto.txt belongs to the launcher that is already running */
  if (another_launcher()) { notify("LILFORKgen is already running. To load another version, restart the PS5"); return 1; }
  if (lpz_framegen_running()) { notify(LPZ_BOTH_MSG); return 1; }
  /* (LILFORKgen) own folder /data/lfg: nothing is taken over from /data/lpz. Without a config.txt, a fresh one with the
   * LILFORKgen defaults is written here; lossless.pack is always copied by the player. */
  int reset = !access("/data/lfg/reset", F_OK);   /* (LILFORKgen) an empty /data/lfg/reset file: all settings back to the defaults */
  if (reset) { remove("/data/lfg/config.txt"); remove("/data/lfg/reset"); }
  if (access("/data/lfg/config.txt", F_OK)) { g_has_lsfg = access("/data/lfg/lossless.pack", R_OK) == 0; settings_load(); g_modo_saved = g_set.modo; settings_save(); }
  /* (0036) one log: launcher, boot3 and frame gen write to /data/lfg/LFG_LOG.txt (each opens it with "a", unbuffered, one
   * line per write). The one from the previous load becomes LFG_LOG_prev.txt (after a kernel panic the crash is in it). The old
   * separate files are removed, so nobody sends an old log. */
  remove("/data/lfg/LFG_LOG_prev.txt"); rename("/data/lfg/LFG_LOG.txt", "/data/lfg/LFG_LOG_prev.txt");
  { static const char *const old[] = {"/data/lfg/auto.txt", "/data/lfg/auto_prev.txt", "/data/lfg/boot3.txt",
                                      "/data/lfg/mihawk.txt", "/data/lfg/mihawk_prev.txt"};
    for (size_t i = 0; i < sizeof old / sizeof *old; i++) remove(old[i]); }
  g_log = fopen("/data/lfg/LFG_LOG.txt", "a");   /* (0040) "a": boot3 and the frame gen write to the same file; with "w" the launcher wrote over them */
  remove("/data/lfg/id.txt");   /* (LILFORKgen) no player ID */
  if (g_log) { uint32_t fw = kernel_get_fw_version();   /* firmware: only to find compatibility problems, stays on the PS5 */
    setvbuf(g_log, NULL, _IONBF, 0);
    fprintf(g_log, "===== LILFORKgen " LPZ_VERSION " | fw %x.%02x | launcher, boot3 and frame gen in this file =====\n",
            (fw >> 24) & 0xff, (fw >> 16) & 0xff); }
  #ifdef LPZ_RUN_ONCE
  logf2("one game session, then exit");
#else
  logf2("launcher: running");
#endif
  if (reset) { logf2("settings reset: config.txt written with the defaults (/data/lfg/reset)"); notify("LILFORKgen: settings reset to the defaults"); }
  logf2("step 1: update cleanup");
  upgrade_clean();
  logf2("step 2: looking for another FPS unlocker");
  /* what the frame gen needs from the FPS Unlocker game patch now comes with LILFORKgen itself (boot3). If the unlocker runs too,
   * it can unlock the FPS (its default is fps=60) and fight over the same fixes: warn. */
  if (unlocker_running()) { logf2("warning: FPS Unlocker is running too (not needed)"); notify("LILFORKgen: the FPS Unlocker is not needed - remove it from autoload"); }
  logf2("step 3: opening the browser menu (port 7979)");
  { int wo = web_open(); char l3[64]; snprintf(l3, sizeof l3, "step 3: browser menu rc=%d", wo); logf2(l3); }
  logf2("step 4: getting the IP");
  { char ip[32] = "", m[160]; for (int i = 0; g_network && i < 10 && !web_ip(ip, sizeof ip); i++) { heartbeat(); sleep(1); }   /* (the network can be slow at boot) */
    logf2(ip[0] ? "step 5: browser menu with IP, sending the notification" : "step 5: no browser menu, sending the notification");   /* (LILFORKgen) the IP does not go into the log */
    if (ip[0]) snprintf(m, sizeof m, "LILFORKgen " LPZ_VERSION " ready - open the game (settings: http://%s:%d). Untested build, own risk", ip, WEB_PORT); else snprintf(m, sizeof m, "LILFORKgen " LPZ_VERSION " ready - open the game. Untested build, own risk");   /* (0042); (fork) waarschuwing: vibe-coded */
    notify(m); }
  { char why[64], l[112]; int ok = lfg_pack_check("/data/lfg/lossless.pack", why, sizeof why);   /* (LILFORKgen) before the game, not after */
    snprintf(l, sizeof l, "lossless.pack %s", why); logf2(l);
    if (!ok) { char m[200]; snprintf(m, sizeof m, "LILFORKgen: lossless.pack %s. Build it with the LFG Builder and copy it to /data/lfg/ - until then the game stays at 30 FPS", why); notify(m); } }
  lpz_power_open(NULL); logf2(g_pw_open == 3 ? "rest mode: system flags readable (0070)" : "rest mode: system flags not readable, continuing as before (0070)"); lpz_rest_trace_start();   /* (0070) */
  logf2("step 7: waiting for the game");
  remove("/data/lfg/boot3_quieto");   /* (0035) the 1st wait notifies ("ready"); the next ones do not */
  pid_t last_pid = -1;   /* (0058) the game from the previous cycle */
  for (int ciclo = 1; ; ciclo++) {
    char line[200];
    /* (0036) the log does not grow forever: past the limit it becomes LFG_LOG_prev.txt (nothing else is writing now) */
    if (g_log && ftell(g_log) > 512 * 1024) {   /* (LILFORKgen) 512 KB (era 2 MB) */ fclose(g_log); remove("/data/lfg/LFG_LOG_prev.txt");
      rename("/data/lfg/LFG_LOG.txt", "/data/lfg/LFG_LOG_prev.txt"); g_log = fopen("/data/lfg/LFG_LOG.txt", "a");   /* (0040) "a": boot3 and the frame gen write to the same file; with "w" the launcher wrote over them */
      if (g_log) setvbuf(g_log, NULL, _IONBF, 0); logf2("log passed 512 KB: moved to LFG_LOG_prev.txt"); }
    /* 1. no game: start boot3 (it waits for the game) */
    if (ciclo == 1) while (find_game() > 0) idle(2);   /* (if started with the game open, wait for it to close) */
    else {   /* (0035) the game just closed: the system is still tearing it down. No new payload or notification
              * in between. (0058) 3 s in a row without the game is enough (was 10: whoever reopened quickly got no frame gen, boot3
              * already found the game open); and if the game reopens in between (another pid), boot3 catches the launch right away */
      /* (0059) on a console: reopening within ~2 s, boot3 was still too late (game heap already created). Now: the old process
       * left the list -> half a second -> boot3 already waiting (it checks every 1 ms) */
      /* (0061) crash when closing the game on a console with 0059 (cause not proven: the log did not reach the disk). Back to waiting
       * for the system to tear the game down (5 s in a row without it), checking every 0.1 s: if the game reopens in between, boot3 goes
       * right away (then there is no teardown in progress) */
      for (int quiet = 0; quiet < 50; ) { pid_t g = find_game(); if (g > 0 && g != last_pid && !game_leaving(g)) break;
        quiet = g > 0 ? 0 : quiet + 1; usleep(100000); }
    }
    { FILE *q = fopen("/data/lfg/boot3_quieto", "w"); if (q) fclose(q); }   /* (0042) boot3 always quiet on "ready": the launcher gives the notification */
    remove("/data/lfg/boot3_avisou");                                       /* (0042) failure already notified: only for this cycle */
    if (lpz_framegen_running()) { logf2("LPZ Framegen is running too: stopping, nothing applied"); notify(LPZ_BOTH_MSG); break; }
    int r = launch_retry(elf_boot3, elf_boot3_end, 10, -1);   /* (0058) */
    snprintf(line, sizeof line, "cycle %d: boot3 started rc=%d", ciclo, r); logf2(line);
    if (r) { if (find_game() > 0) last_pid = find_game(); idle(10); continue; }
    /* 2. wait for the game to open and the 3rd buffer to be registered */
    pid_t pid = -1;
    last_pid = -1;
    /* (fix 0003) boot3 gives up after 10 min without the game (it checks every 1 ms); without it nobody prepares the game:
     * start it again, right after it exits (601 s), until the game opens */
    { time_t t0 = time(NULL);
      for (;;) { pid = find_game(); if (pid > 0) break; idle(1);
        if (!lpz_power_ok()) { t0 = time(NULL); continue; }   /* (0070) does not start boot3 in rest mode; counts again after waking up */
        if (time(NULL) - t0 >= 601) { FILE *q = fopen("/data/lfg/boot3_quieto", "w"); if (q) fclose(q);   /* (0035) no notification */
          r = launch(elf_boot3, elf_boot3_end); t0 = time(NULL);
          snprintf(line, sizeof line, "cycle %d: 10 min without the game, boot3 started again rc=%d", ciclo, r); logf2(line); } } }
    int ok = 0;
    /* safety net: boot3 freezes the game (SIGSTOP) to apply the fixes; if it dies in the middle, the game
     * would stay stopped forever. In the first 30 s, send SIGCONT every second (no effect if it is already running). */
    int hdr = 0, waited = 0;
    for (int t = 0; t < 600 && find_game() == pid && !game_leaving(pid); t++, waited = t) {   /* (0008) */
      if (t >= 3 && t < 30) kill(pid, SIGCONT);
      uint32_t st = third_buffer_state(pid);
      if (st == 2) { ok = 1; break; }
      if (st == 3) { hdr = 1; break; }
      idle(1);
    }
    { uint8_t fm = 0; if (find_game() == pid) kernel_proc_copyout(pid, BASE + 0xE7BBA94, &fm, 1);   /* (0042) the real screen format */
      snprintf(line, sizeof line, "cycle %d: game pid=%d 3rd buffer=%d display=%s", ciclo, pid, ok, fm == 24 ? "HDR" : fm == 28 ? "SDR" : "?"); logf2(line); }
    if (ok) { uint32_t ax[2] = {0}; kernel_proc_copyout(pid, BASE + 0xE7C6F80 + 0x28, ax, sizeof ax);   /* (0037) */
      snprintf(line, sizeof line, "cycle %d: game 2nd video output=%s, its entry %s", ciclo, ax[1] ? "ON" : "off",
               ax[0] == 2 ? "returned" : ax[0] == 1 ? "NOT returned" : "(old routine)"); logf2(line); }
    if (!ok) {   /* (0036) the full reason, with the state of the 3rd buffer routine */
      uint32_t g[10] = {0}; if (find_game() == pid) kernel_proc_copyout(pid, BASE + 0xE7C6F80, g, sizeof g);
      snprintf(line, sizeof line, "cycle %d: 3rd buffer registration: state=%u index=%u rc_alloc=%d rc_map=%d count=%u options=%u (waited %d s)",
               ciclo, g[0], g[1], (int)g[6], (int)g[7], g[8], g[9], waited); logf2(line);
      { uint32_t ax[2] = {0}; if (find_game() == pid) kernel_proc_copyout(pid, BASE + 0xE7C6F80 + 0x28, ax, sizeof ax);   /* (0037) */
        snprintf(line, sizeof line, "cycle %d: 2nd video output=%u entry=%u", ciclo, ax[1], ax[0]); logf2(line); }
      const char *why = hdr ? "game in HDR but the routine has no HDR mode (old boot3?)"
                      : find_game() != pid || game_leaving(pid) ? "the game closed before registering its display buffers"
                      : g[0] == 0 ? "the 3rd buffer routine did not run (boot3 missed the game start: see the boot3 lines above)"
                      : g[0] == 1 ? "the routine ran but the buffer was not created (see rc_alloc/rc_map)"
                      : g[0] > 3 ? "another tool wrote into LILFORKgen memory (mod menu or patch)"
                      : "10 min without the 3rd buffer";
      snprintf(line, sizeof line, "cycle %d: frame gen NOT started: %s", ciclo, why); logf2(line);
    }
    if (hdr) {
      if (!boot3_warned()) notify("LILFORKgen: 60 FPS couldn't start. The game runs at 30 FPS - restart the game to try again");
    } else if (ok) {
      idle(8);                                     /* deixa a abertura assentar */
      if (find_game() == pid) {
        g_web_want = 0; web_close();               /* the page moves to the injector (changes right away) */
        r = launch_retry(elf_mihawk, elf_mihawk_end, 30, pid);   /* (0058) */
        snprintf(line, sizeof line, "cycle %d: frame gen started rc=%d", ciclo, r); logf2(line);
      }
    } else {
      if (find_game() == pid && !game_leaving(pid) && !boot3_warned()) notify("LILFORKgen: 60 FPS couldn't start. The game runs at 30 FPS - restart the game to try again");
    }
    /* 3. wait for the game to close */
    while (find_game() == pid) { if (g_web_want) idle(1); else { heartbeat(); usleep(100000); }
      if (lpz_power_ok() && !access("/data/lfg/repouso_parou", F_OK)) { remove("/data/lfg/repouso_parou");   /* (0070) */
        logf2("PS5 woke up: frame gen had turned itself off before rest mode");
        notify("LILFORKgen: 60 FPS turned off for rest mode. Restart the game to turn it back on"); } }   /* (0059) with the frame gen running (page with it) notices the close within 0.1 s (was up to 2 s) */
    last_pid = pid;
    snprintf(line, sizeof line, "cycle %d: game closed", ciclo); logf2(line);
#ifdef LPZ_RUN_ONCE
    /* (LILFORKgen) one session only: the game closed, the launcher exits. Nothing keeps running in the background until the next load. */
    logf2("one session only (LPZ_RUN_ONCE): game closed, exiting. Load LILFORKgen again before the next game start");
    notify("LILFORKgen: game closed, LILFORKgen stopped. Load it again before the next game start");
    break;
#endif
    g_web_want = 1;   /* (0059) no 2 s wait here: boot3 has to be waiting before the game reopens */
  }
  return 0;
}
