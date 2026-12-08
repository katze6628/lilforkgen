/* Frame gen running inside the game. State shared between blob and injector. */
#pragma once
#include <stdint.h>
/* (0038) state moved from RVA 0xE7C7000 (a bss page VI-Patch uses: "Unlock hidden settings", 120 Hz...) to RVA
 * 0xDC86000 (free; HSgod's FPS Unlocker and gk-lpz only use it from 0xDC86F00). Idea and map from Kuri - LPZ. */
#define MH_STATE_ADDR (0x400000ULL + 0xDC86000ULL)
/* (0038) the blob no longer has a fixed address: it lives at the end of the game's .eh_frame (shared/ehcave.h); main.c defines MH_BLOB_ADDR */
#define MH_BLOB_MAX   0x1680ULL   /* = EH_BLOB_MAX (0039: up to the end of the area, fg_base went past 0x1600) */
#define MH_MAGIC      0x38304C4F4E454D4DULL /* "MMENOL08" */
#define MH_FMT_ADDR   (0x400000ULL + 0xE7BBA94)
#define MH_OFF_STREAM 0x70000ULL
#define MH_STREAM_SLOT 0x8000ULL            /* streams: k=0, k=1, foto */
#define MH_PAD_GOT    (0x400000ULL + 0xa3ea780)
#define MH_RATE_GOT   (0x400000ULL + 0xa3eaab8)   /* (0009) sceVideoOutSetFlipRate in the game's GOT (NID CBiu4mCE1DA) */
#define MH_OFF_UI     0xC0000ULL
#define MH_UI_ROWS 16
#define MH_UI_COLS 44
#define MH_UI_BYTES (64 + MH_UI_ROWS * MH_UI_COLS + MH_UI_ROWS)
#define MH_DONE_VALUE 0x600DF00Du
struct mh_state {
  uint64_t magic;
  uint64_t fn_dmsize, fn_alloc, fn_map, fn_munmap, fn_release, fn_setflip, fn_submit;
  uint64_t size;                         /* bytes a alocar */
  uint64_t calls, gen_frames, skip_space, skip_bad, skip_idx;
  int32_t stage, req_stop, mode, after_stop;
  int32_t rc_alloc, rc_map, rc_submit, rc_munmap, rc_release, fmt;
  int64_t phys; uint64_t va;
  uint32_t slot_words[8], last_words;    /* words of each list (slot) */
  uint32_t snap_idx, pad;
  uint64_t fn_mmap, stg;                 /* staging area (common memory, 1 MiB) */
  int32_t rc_stg, rc_stg_unmap;
  uint64_t copy_off, copy_len;           /* request: copy stg[0..len) to va+off */
  uint32_t copy_seq, copy_done;
  int32_t gen_idx, wait_rc;              /* index of the 3rd display buffer */
  uint64_t fn_wait, skip_wait;           /* sceAgcDriverWaitUntilSafeForRendering */
  uint64_t fn_fliprate; int32_t rate_set, rc_rate, rc_rate_back, rate_tick;   /* sceVideoOutSetFlipRate; rate_set conta as chamadas */
  int32_t rate_fix, held_run;            /* (v1.2.1, PR #25) 60 Hz again after the game went back to 30 Hz by itself; frames held afterwards */
  /* (0019) minimum time per game delivery (rdtsc; 0 = off) and how many deliveries came too early */
  uint64_t min_ticks, rel_tsc; uint32_t fast_n, rate_hooked;   /* (0020) fast_n: half ms held only by the minimum; rate_hooked: rate hook active */   /* rel_tsc: when the previous frame was released */
  /* FPS counter on screen */
  uint32_t ov_on, ov_real10, ov_tela10, pad6;
  uint32_t slot_ov[8][3];                /* [slot][overlay j]: position (words) of the 3 parameters */
  /* pacing diagnostics: per flip call, rdtsc + sceVideoOutGetFlipStatus */
  uint64_t fn_flipstatus; uint32_t ring_i, pad7;
  /* queue limiter (latency): before the frame, wait until pending <= fila_max (0 = off) */
  uint64_t fn_usleep; int32_t fila_max, pad8; uint64_t lat_waits, lat_wait_us, lat_timeouts;
  struct { uint64_t tsc, flips, last_flip_tsc; uint32_t pending, curbuf, idx, gcq, wait_us, pend_after; } ring[32];
  /* controller: hook on the game's scePadReadState (GOT 0xa3ea780) */
  uint64_t fn_padread; uint32_t pad_buttons, pad_seq, pad_or, menu_open, pad_masked, pad_rc;
  uint8_t pad_sticks[4];
  /* menu: frame gen on/off, combinations the game does not see, menu text */
  int32_t fg_on, rate_mode;              /* rate_mode: 0 = untouched, 1 = 60 Hz, 2 = 30 Hz */
  uint32_t mask_c1, mask_c2;             /* combinations (3 buttons): with all pressed the game gets an idle controller */
  uint32_t slot_rc[8], rc_scale;         /* RCAS (MihawkGen only): always 0 now; kept so the blob layout stays the same */
  /* lists: live = slot k * nvar + (hist % nvar); "game only" = solo0 + k; snapshot = slot 2 */
  uint64_t off_stream, off_ui;
  uint32_t nvar, hist, solo0, pipe_kind;  /* pipe_kind: 8 = Lossless + Guard (the only one) */
  int32_t use_ib, pad9;                  /* 1: the list goes in through INDIRECT_BUFFER (4 words) */
  uint32_t solo_frames;
  /* space in the game's list (words) each frame, and the list structure (to find the space request) */
  uint32_t sp_hist[16], sp_min, margin;   /* sp_hist[i]: frames with space in [i*1024, (i+1)*1024) */
  uint64_t cb_dump[16]; uint32_t cb_dumped, use_grow;   /* use_grow: asks for more space through the game's own routine */
  uint32_t grow_calls, grow_ok;
  /* capture (diagnostics): list section that only runs when cap_req; otherwise it becomes NOP */
  uint32_t slot_cap[8][2];                /* [slot]: position and size (words) of the section */
  uint32_t cap_req, cap_done;
  /* extra frame (Private): when the game is late, 2 generated frames (t = 1/3 in the 3rd buffer, 2/3 in the 4th) instead of 1.
   * Own lists at va + off_dbl + k * MH_DBL_SLOT (the 8 normal lists stay as they are). */
  uint64_t off_dbl, dbl_ticks;           /* dbl_ticks: one screen refresh (16.67 ms) in rdtsc */
  int64_t dbl_acc;                       /* balance: game time - time covered by the flips sent (rdtsc) */
  uint32_t dbl_words[2], dbl_ov[2][4];
  int32_t gen_idx2, dbl_on;              /* gen_idx2: index of the 4th buffer (-1 = none) */
  uint32_t dbl_pend_max, dbl_frames;     /* only doubles if the queue has at most dbl_pend_max pending flips */
  uint32_t game_flip_mode, force_vsync;  /* flip mode the game asks for; 1 = at flips, modes without vsync (2 hsync, 3/6 window) become vsync (no tearing) */
  uint64_t fn_vblank, vbl_count;         /* (0006) sceVideoOutGetVblankStatus: screen vblanks (the injector measures the Hz) */
  uint64_t fn_rate_game;                 /* (0009) original sceVideoOutSetFlipRate (the game calls it through the blob) */
  uint32_t game_rate_calls, game_rate_held; int32_t game_rate_last, rate_pad0009;   /* game requests; held at 60 Hz; last value */
  /* (0039) the game's screen when the frame gen turned on (idea from gk-lzp-lsfg): if the game swaps its display buffers, the format
   * (HDR/SDR) or the reset notice, the routine stops generating (the lists would point to the old memory) until the game reopens */
  uint64_t disp_buf0, disp_buf1;
  uint32_t disp_reset, disp_fmt, disp_trip, disp_pad;
  /* (0057) more than one controller read by the game (e.g. a virtual controller): last state of each; pad_buttons = OR of them */
  uint32_t pad_h[4], pad_hb[4];
  /* (0072) rest pause: the injector turns it on at the PS5's 1st notice (~130 ms before the game freezes) and off on wake-up.
   * On: none of our lists goes to the GPU (neither generated nor "game only"); the real frame goes 2x as in a normal pause */
  uint32_t rest_hold, rest_holds;
  uint8_t ui[MH_UI_BYTES];               /* copied to va + MH_OFF_UI every frame */
};
/* (LILFORKgen) the blob is LPZ Framegen's prebuilt one (blob_bin.h): the layout above must stay exactly as it is */
_Static_assert(sizeof(struct mh_state) == 3456 && __builtin_offsetof(struct mh_state, slot_cap) == 0x960 &&
               __builtin_offsetof(struct mh_state, ui) == 3456 - MH_UI_BYTES, "mh_state layout changed: the prebuilt blob would break");
#define MH_STG_SIZE 0x100000ULL
#define MH_DBL_SLOT 0x10000ULL
#define MH_OFF_DBL 0x100000ULL           /* double lists (2 x 64 KB) */
#define MH_OFF_DBL_TABLES 0x120000ULL    /* tables of the passes that write to the 4th buffer */
_Static_assert(sizeof(struct mh_state) <= 0xF00, "estado grande demais");
