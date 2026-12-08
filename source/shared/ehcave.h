// SPDX-License-Identifier: GPL-3.0-or-later
// Kuri - LPZ (derivative of LPZ Framegen by Lilpez, GPL-3.0-or-later)
/* [unified] Code cave at the END of the game's .eh_frame (RVA computed at runtime).
 *
 * Why: the .text caves (0x8F69300-0x8F6C000, ~11 KB) and the bss (0xE7C6000-0xE7C8000) belong to VI-Patch: with all its
 * options (radio, freecam, gyro, clothing, Mandy...) no gap is left, and VI-Patch turns off its feature if it finds its cave taken.
 * VI-Patch / PS Patch System do not use the game's .eh_frame, so our code lives there and competes with nothing from VI-Patch.
 *
 * Technique: the same one PS Patch System (illusionyy, Apache-2.0; patch/patch_shellcore.c) and VI-Patch use for SceShellCore:
 * kernel_mprotect(RWX) of the module + code at the end of .eh_frame. The dynlib object layout comes from PS Patch System (shared/dynlib.h).
 * Cost: ~6 KB of unwind data at the end of .eh_frame are overwritten; they only matter if the game throws/debugs a C++ exception.
 *
 * game patch (3rd buffer routine) and the injector (blob) compute the SAME address: it does not have to be passed between them.
 */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <ps5/kernel.h>

#define EH_BASE_VA     0x400000ULL     /* the game's eboot */
#define EH_SPAN        0x1900u         /* 6400 B reservados */
#define EH_CAVE3_OFF   0x0000u         /* 3rd buffer routine: up to 0x200 B */
#define EH_CAVE3_MAX   0x0280u   /* (0069 LPZ) the routine grew (following registrations): 0x200 -> 0x280 */
#define EH_BLOB_OFF    0x0280u         /* blob de mihawk: hasta 0x1600 B */
#define EH_BLOB_MAX    0x1680u         /* (0039 LPZ) up to the end of the area: we do not use the space of Kuri's 120 Hz wrapper */
#define EH_F120_OFF    0x1800u         /* (Kuri) sceVideoOutOpen 120 Hz wrapper: NOT used here (the blob may take this space) */
#define EH_F120_MAX    0x0080u
#define EH_TAIL_KEEP   0x40u           /* the terminator and the last chunk of .eh_frame are kept */
#define EH_MIN_SIZE    0x10000u

struct eh_obj {   /* dynlib_obj_t de PS5 (PS Patch System shared/dynlib.h) */
  unsigned long next, path, unknown0[2]; unsigned int refcount; unsigned long handle;
  unsigned long mapbase, mapsize, textsize, database, datasize, unknown1, unknown1size, entry, unknown2, vaddrbase;
  unsigned int tlsindex; unsigned long tlsinit, tlsinitsize, tlssize, tlsoffset, tlsalign, pltgot, unknown3[6], init, fini;
  unsigned long eh_frame_hdr, eh_frame_hdr_size, eh_frame, eh_frame_size; int status, flags;
  unsigned long unknown4[5], dynsec, unknown5[6];
};

/* main module (mapbase == 0x400000) from the process object list: proc + 0x3e8 */
static int eh_main_obj(pid_t pid, struct eh_obj *o) {
  intptr_t kproc = kernel_get_proc(pid); unsigned long k = 0;
  if (!kproc || kernel_copyout(kproc + 0x3e8, &k, 8) < 0) return -1;
  for (int n = 0; k && n < 512; n++) {
    if (kernel_copyout((intptr_t)k, o, sizeof *o) < 0) return -1;
    if (o->mapbase == EH_BASE_VA) return 0;
    k = o->next;
  }
  return -1;
}

/* VA of the start of the cave (16-aligned), or 0 if it cannot be guaranteed. Writes nothing. */
static uint64_t eh_cave_base(pid_t pid, FILE *log) {
  struct eh_obj o; memset(&o, 0, sizeof o);
  if (eh_main_obj(pid, &o)) { if (log) fprintf(log, "eh-cave: main module not found\n"); return 0; }
  uint64_t ehe = o.eh_frame + o.eh_frame_size;
  if (!o.eh_frame || o.eh_frame_size < EH_MIN_SIZE || o.eh_frame < o.mapbase || ehe > o.mapbase + o.mapsize) {
    if (log) fprintf(log, "eh-cave: .eh_frame not valid (%#lx +%#lx, map %#lx +%#lx)\n", o.eh_frame, o.eh_frame_size, o.mapbase, o.mapsize);
    return 0;
  }
  uint64_t base = (ehe - EH_TAIL_KEEP - EH_SPAN) & ~0xFULL;
  if (base < o.eh_frame) return 0;
  if (log) fprintf(log, "eh-cave: .eh_frame %#lx +%#lx -> cueva %#llx..%#llx\n", o.eh_frame, o.eh_frame_size,
                   (unsigned long long)base, (unsigned long long)(base + EH_SPAN));
  return base;
}

/* RWX (7) on the 16 KB pages that cover the cave, like PS Patch System; confirms it stayed executable. */
static int eh_make_exec(pid_t pid, uint64_t base, FILE *log) {
  intptr_t pg = (intptr_t)(base & ~0x3fffULL); size_t n = (size_t)(((base + EH_SPAN + 0x3fff) & ~0x3fffULL) - (uint64_t)pg);
  int rc = kernel_mprotect(pid, pg, n, 7);
  int prot = kernel_get_vmem_protection(pid, pg, n);
  if (log) fprintf(log, "eh-cave: mprotect(RWX) rc=%d prot=%#x\n", rc, prot);
  return (rc == 0 && prot >= 0 && (prot & 7) == 7) ? 0 : -1;
}

/* writes and verifies (without restoring the protection: it has to stay executable) */
static int eh_write(pid_t pid, uint64_t addr, const void *buf, size_t len) {
  static uint8_t chk[0x1800];
  if (len > sizeof chk) return -1;
  if (kernel_proc_copyin(pid, buf, (intptr_t)addr, len)) return -2;
  if (kernel_proc_copyout(pid, (intptr_t)addr, chk, len)) return -3;
  return memcmp(chk, buf, len) ? -4 : 0;
}
