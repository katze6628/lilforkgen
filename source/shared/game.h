/* LILFORKgen: finding the game and asking how it is doing, shared by the launcher, the game patch and the frame gen.
 * Before, each part had its own copy (one of them leaked memory and could loop forever on a bad process list).
 * Through sysctl: the start of kinfo_proc has the same layout on every firmware, so no kernel offsets are needed.
 * Needs <sys/types.h>, <sys/sysctl.h>, <sys/user.h>, <stdlib.h>, <string.h> and <stdint.h> first. */
#pragma once
#include <errno.h>
#ifndef P_WEXIT
#define P_WEXIT 0x02000   /* sys/proc.h: exiting */
#endif
#ifndef SZOMB
#define SZOMB 5           /* sys/proc.h: zombie */
#endif
#ifndef SSTOP
#define SSTOP 4           /* sys/proc.h: stopped or suspended */
#endif
#ifndef P_STOPPED
#define P_STOPPED (0x20000 | 0x40000 | 0x80000)   /* sys/proc.h: P_STOPPED_SIG | _TRACE | _SINGLE */
#endif

typedef struct { uint32_t app_id; uint64_t u1; uint32_t app_type; char title_id[10]; char u2[0x3c]; } app_info_t;
int sceKernelGetAppInfo(pid_t pid, app_info_t *info);

/* pid of PPSA38500 (eboot.bin with a title ID containing 38500), or -1 */
static pid_t find_game(void) {
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0}; size_t sz = 0; pid_t found = -1;
  if (sysctl(mib, 4, NULL, &sz, NULL, 0)) return -1;
  sz += sz / 8 + 16 * 1024;   /* headroom: new processes between the two calls */
  void *buf = malloc(sz); if (!buf) return -1;
  if (sysctl(mib, 4, buf, &sz, NULL, 0)) { free(buf); return -1; }
  for (char *p = buf, *end = (char *)buf + sz; p + sizeof(int) <= end;) { struct kinfo_proc *ki = (struct kinfo_proc *)p;
    if (ki->ki_structsize <= 0 || p + ki->ki_structsize > end) break;   /* size 0 or cut short: stop, no endless loop */
    p += ki->ki_structsize;
    if (strcmp(ki->ki_comm, "eboot.bin")) continue;
    app_info_t ai; memset(&ai, 0, sizeof ai);
    if (!sceKernelGetAppInfo(ki->ki_pid, &ai) && strstr(ai.title_id, "38500")) { found = ki->ki_pid; break; } }
  free(buf); return found;
}

/* last ki_stat / ki_flag seen by game_state (for the log) */
static int g_last_stat; static long g_last_flag;
/* 0 = running, 1 = stopped/suspended (rest mode: wait without touching), 2 = exiting or closed */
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
/* the game is closing or has closed: do not touch it */
static inline int game_leaving(pid_t pid) { return game_state(pid) == 2; }
/* the game is suspended (rest mode) */
static inline int game_suspended(pid_t pid) { return game_state(pid) == 1; }
