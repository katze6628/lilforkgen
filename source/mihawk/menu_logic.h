/* Frame gen settings menu (logic in the injector; drawing in menu.comp).
 * The injector reads the controller (hook on the game's scePadReadState), handles the 3-button combinations,
 * builds the menu text in mh_state.ui and writes the choices to /data/lfg/config.txt.
 * Included in main.c (uses kernel_proc_copyin/out, MH_STATE_ADDR and struct mh_state). */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* scePadReadState buttons */
#define BT_UP 0x10u
#define BT_RIGHT 0x20u
#define BT_DOWN 0x40u
#define BT_LEFT 0x80u
#define BT_L1 0x400u
#define BT_R1 0x800u
#define BT_TRI 0x1000u
#define BT_CIRCLE 0x2000u
#define BT_CROSS 0x4000u
#define BT_SQUARE 0x8000u
#define BT_OPTIONS 0x8u
#define BT_L3 0x2u
#define BT_R3 0x4u
#define BT_TOUCH 0x100000u

struct combo { uint32_t mask; const char *name; };
static const struct combo COMBOS[] = {
  {BT_L1 | BT_R1 | BT_RIGHT, "L1+R1+Right"},
  {BT_L1 | BT_R1 | BT_LEFT, "L1+R1+Left"},
  {BT_L1 | BT_R1 | BT_UP, "L1+R1+Up"},
  {BT_L1 | BT_R1 | BT_DOWN, "L1+R1+Down"},
  {BT_L1 | BT_R1 | BT_SQUARE, "L1+R1+Square"},
  {BT_L1 | BT_R1 | BT_TOUCH, "L1+R1+Touchpad"},
  {BT_L1 | BT_R1 | BT_OPTIONS, "L1+R1+Options"},
  {BT_L3 | BT_R3 | BT_RIGHT, "L3+R3+Right"},   /* (v1.2.1) without L1+R1: does not clash with cheat shortcuts that use L1+R1 */
  {BT_L3 | BT_R3 | BT_LEFT, "L3+R3+Left"},
};
#define NCOMBOS ((int)(sizeof COMBOS / sizeof COMBOS[0]))

static const char *SHARP_NAME[] = {"Off", "1 (soft)", "2", "3", "4 (default)", "5", "6 (strong)"};
static const float SHARP_VAL[] = {-1.0f, 2.0f, 1.5f, 1.1f, 0.7f, 0.45f, 0.2f};   /* RCAS: scale = 2^-value */
#define NSHARP 7
static const int RES_VAL[] = {50, 55, 60, 65, 67};
#define NRES 5

struct settings {
  int fg, modo, res, sharp, fila, fps, c_menu, c_fg, fluxo, preset, gfx, fx, blur;   /* fx: Guard switches (1 subtitle, 2 edge, 4 text, 16 car zone without check, 32 no check at all) */   /* res, sharp, c_menu, c_fg, fluxo: indices; gfx: 0 Performance, 1 Native */
};
#ifdef LPZ_STABLE
/* (fork) stable profile: queue 3 ("Smoother") = steadier pacing, a little more delay. The rest as the default. */
static struct settings g_set = {1, 7, 2, 4, 3, 0, 0, 1, 0, 1, 0, 49, 0};
#else
static struct settings g_set = {1, 7, 2, 4, 2, 0, 0, 1, 0, 1, 0, 49, 0};
#endif   /* (30/11) defaults: preset Performance (generator + character + subtitle), queue 2, no FPS on screen */
static const int FLUXO_PCT[] = {50, 65, 75};
static const char *const MODO_CFG[] = {"mihawk", "lossless", "qualidade", "vetores", "captura", "hibrido", "guard", "mihawkguard"};
static const char *const MODO_NAME[] = {"MihawkGen (no Guard)", "Lossless", "Lossless Quality", "Game vectors", "Capture (test)", "Lossless + vectors", "Lossless + Guard", "MihawkGen + Guard"};
/* order in the menu (Quality and Capture only through the config) */
static const int MODO_CICLO[] = {6, 7, 1, 0};
#define NCICLO 4
#define NMODO 4   /* the 5th (capture) only through the config */
#define NFLUXO 3
/* PRESETS: what most people need to choose. */
struct preset { const char *name, *d1, *d2; int fx, blur; };
/* The preset only picks the image fixes (Guard switches, fx) and the motion blur; the generator is picked separately. */
static const struct preset PRESETS[] = {
  {"Balanced",    "Best image: all image fixes.",          "Heavier. Needs SDR.",             23, 0},   /* (06/12) no motion blur */
  {"Performance", "Lightest: character + subtitle fix.",      "Recommended for most players.",   49, 0},
  {"Custom",      "Your own mix, set in More settings:",   "image fixes and sharpness.", -1, 0},   /* (0026) */
};
#define NPRESET 3
#define PRESET_CUSTOM 2
#define PRESET_PADRAO 1   /* Performance */
#ifdef NO_LSFG
static int g_has_lsfg = 0;   /* distribution build: Lossless only with the player's pack (/data/lfg/lossless.pack) */
#else
static int g_has_lsfg = 1;   /* Lossless available (shaders from the player's Lossless.dll) */
#endif
static void preset_apply(int i) { if (i != PRESET_CUSTOM) { g_set.fx = PRESETS[i].fx; g_set.blur = PRESETS[i].blur; } g_set.preset = i; }
/* Can Lossless be chosen? Yes when the player's pack is loaded. */
static char g_pack_msg[96] = "built in";   /* result of loading the pack (goes to the log) */
static int lossless_ready(void) { return g_has_lsfg; }
static int preset_guess(void) {   /* old config without a preset: find the one that matches */
  for (int i = 0; i < PRESET_CUSTOM; i++) if (PRESETS[i].fx == g_set.fx) return i;
  return PRESET_CUSTOM;
}
static int g_res_boot = 2;                             /* resolution the game opened with */
static int g_vg_stage = 2;   /* game vectors: 1 = only measure/project/fill (generated = copy of the current one), 2 = full */
static int g_vg_hold = 0;    /* game vectors: frame gen held until the final textures are found */
static int g_ib = 0;  /* off: on the PS5 the INDIRECT_BUFFER from the game's list froze the launch */                                   /* list by INDIRECT_BUFFER (lista_ib=0 turns it off) */
static int g_hdr_opt = 1, g_hdr_boot = 1;   /* "hdr=1": frame gen with the game in HDR too (experimental; boot3 reads it when the game opens) */
static int g_hdr_guard = 1, g_network =
#ifdef LPZ_OFFLINE
  0;   /* (fork) everything local: no web page, no report, no version check */
#else
  1;
#endif
/* (0012) g_network: 0 = no page and no report */
static int g_hdr_guard_dummy_0004;   /* in HDR the plain generator stays (30/11: the game's vector texture arrives with GARBAGE in HDR; "hdr_guard=1" only for testing) */
static int g_hdr_now = 0;                   /* the game is in HDR this session (the injector fills it in) */
/* (0041) in HDR the game delivers the same vectors/depth as in SDR (2304x1296, found after the 2nd search); the "garbage texture"
 * of 30/11 was the 2304x1312 one at launch. /data/lfg/hdr_sem_vetores
 * (read live) goes back to the old mode: only Performance, Guard without vectors, no blur */
static int g_hdr_novec = 0;
#define HDR_LIM (g_hdr_now && g_hdr_novec)
static int g_modo_saved = 0, g_fluxo_saved = 0;        /* saved mode/flow: only after 10 s running without problems */
/* (native 1440p, from thegl0w) boot3 reads these keys when the game opens; the injector only keeps them in the file, follows the scale
 * and shows the output item. saida=1440 turns on the 2560x1440 swapchain; nativo (default 1 with
 * saida=1440) also swaps the video mode table (the game sees a 1440p screen); res_1440: scene scale at 1440p
 * (native: % of 2560x1440, 50..100; without native: % of 4K, 50..66). -1 = was not in the file */
static int g_tv_res;   /* (06/12) Auto: the TV resolution boot3 found (/data/lfg/tv_res.txt), only for display */
static int g_saida = 1440, g_saida_boot = -1,   /* (LILFORKgen) only 1440p or 1080p, default 1440p */   /* (0068) without the key = 4K: Auto left the map and phone wrong on 1080p screens (issue #98) */
       g_nativo = -1, g_res1440 = -1, g_res1080 = -1, g_saida_cb = -1, g_ui1440 = -1;   /* (1080p) saida=1080, res_1080 */
static int g_out_res;   /* (1440p/1080p) 1440 or 1080: output smaller than 4K this session (0 = 4K). Formerly g_out1440 */
static int g_native;       /* the injector found native 1440p on this session (mode table at 2560x1440) */
static int g_rb_hold;      /* 1440p: tables/lists being rebuilt or the rebuild failed: frame gen paused until a complete one */
/* (06/12) the TAA2U scale applies to the size of the game's display buffers (the max size function, 0x62eade0, multiplies by it). Measured on a console: SDR native 1080p, 50% = 960x540 targets (1920x1080 buffers); HDR, where the buffers are always 4K, 90% = 3456x1944 (HDR overflowed the video memory pool). That is why HDR does not use native (see apply_saida); with native (SDR only) the calculation is on the output. */
static int res_native_of(int pct) { int p = pct * 3 / 2; return p > 100 ? 100 : p; }   /* the same render size as pct% of 4K */
/* scale boot3 used: native = res_1440 from the config, else the launch Render resolution x 1.5; without native = 67 (the game's 2/3) */
__attribute__((unused)) static int res1440n_pct(void) { return g_res1440 >= 50 && g_res1440 <= 100 ? g_res1440 : res_native_of(RES_VAL[g_res_boot]); }
/* (1080p) the same calculation as boot3: res_1080 from the config (50..100), else Render resolution x 2 up to 100% (1920x1080) */
__attribute__((unused)) static int res1080n_pct(void) { int p = RES_VAL[g_res_boot] * 2; return g_res1080 >= 50 && g_res1080 <= 100 ? g_res1080 : p > 100 ? 100 : p; }
__attribute__((unused)) static int res1440_pct(void) { return g_res1440 >= 50 && g_res1440 < 67 ? g_res1440 : 67; }

#define CFG_PATH "/data/lfg/config.txt"

static int cfg_int(const char *l, const char *key, int *out) {
  size_t n = strlen(key);
  if (strncmp(l, key, n) || l[n] != '=') return 0;
  *out = atoi(l + n + 1); return 1;
}
static void settings_load(void) {
  { FILE *t = fopen("/data/lfg/tv_res.txt", "r"); if (t) { if (fscanf(t, "%d", &g_tv_res) != 1) g_tv_res = 0; fclose(t); } }   /* (06/12) Auto */
  FILE *c = fopen(CFG_PATH, "r"); int have_preset = 0, have_blur = 0;
  if (c) {
    char l[128]; int v;
    while (fgets(l, sizeof l, c)) {
      if (cfg_int(l, "frame_gen", &v)) g_set.fg = v != 0;
      if (!strncmp(l, "modo=", 5)) g_set.modo = !strncmp(l + 5, "mihawkguard", 11) ? 7 : !strncmp(l + 5, "guard", 5) ? 6 : !strncmp(l + 5, "hibrido", 7) ? 5 : !strncmp(l + 5, "captura", 7) ? 4 : !strncmp(l + 5, "vetores", 7) ? 3 : !strncmp(l + 5, "qualidade", 9) ? 2 : !strncmp(l + 5, "lossless", 8) ? 1 : 0;
      if (cfg_int(l, "fluxo", &v) && v >= 0 && v < NFLUXO) g_set.fluxo = v;
      if (cfg_int(l, "res_pct", &v)) { if (v > 60) v = 60;   /* (v1.2.1) v1.1's 65/67% crashed the game */ int best = 0; for (int i = 0; i < NRES; i++) if (abs(RES_VAL[i] - v) < abs(RES_VAL[best] - v)) best = i; g_set.res = best; }
      if (cfg_int(l, "lista_ib", &v)) g_ib = v != 0;
      if (cfg_int(l, "hdr_mode", &v)) g_hdr_opt = 1;   /* (0036) always on: an old hdr_mode=0 is ignored (and written back as 1) */
      if (cfg_int(l, "hdr_guard", &v)) g_hdr_guard = v != 0;
#ifdef LPZ_OFFLINE
      (void)0;   /* (fork) offline build: network stays 0, the config does not turn it back on */
#else
      if (cfg_int(l, "network", &v)) g_network = v != 0;
#endif   /* (0012, idea by danidomi) */
      if (cfg_int(l, "vg_etapa", &v)) g_vg_stage = v;
      if (cfg_int(l, "nitidez", &v) && v >= 0 && v < NSHARP) g_set.sharp = v;
      if (cfg_int(l, "fila_max", &v)) g_set.fila = v >= 3 ? 3 : v > 0 ? 2 : 0;
      if (cfg_int(l, "fps_na_tela", &v)) g_set.fps = v != 0;
      if (cfg_int(l, "atalho_menu", &v) && v >= 0 && v < NCOMBOS) g_set.c_menu = v;
      if (cfg_int(l, "atalho_fg", &v) && v >= 0 && v < NCOMBOS) g_set.c_fg = v;
      if (cfg_int(l, "guard_fx", &v) && v >= 0 && v < 64) g_set.fx = v;
      if (cfg_int(l, "motion_blur", &v) && v >= 0 && v < 4) { g_set.blur = v; have_blur = 1; }
      if (cfg_int(l, "preset_v3", &v) && v >= 0 && v < NPRESET) { g_set.preset = v; have_preset = 1; }   /* (the old "preset" key had other numbering: ignored) */
      if (cfg_int(l, "saida", &v)) g_saida = v == 1080 ? 1080 : 1440;   /* (LILFORKgen) 4K (0) e Auto (-1) antigos viram 1440p */   /* (1440p/1080p) -1 = Auto; without the key = 4K (0068) */
      if (cfg_int(l, "res_1080", &v)) g_res1080 = v;
      if (cfg_int(l, "nativo", &v)) g_nativo = v != 0;
      if (cfg_int(l, "res_1440", &v)) g_res1440 = v;
      if (cfg_int(l, "saida_cb", &v)) g_saida_cb = v != 0;
      if (cfg_int(l, "ui_1440", &v)) g_ui1440 = v != 0;
    }
    fclose(c);
  }
  g_set.modo = 6;   /* (LILFORKgen) only Lossless + Guard */
  if (g_set.modo == 0) g_set.modo = 7;   /* (v1.2.1) "MihawkGen without Guard" is no longer offered: whoever was stuck on it (v1.2 protection) goes back to the default */
  /* (LILFORKgen) without Lossless the frame gen does not run: the mode does not go back to MihawkGen */
#ifdef NO_LSFG
  g_set.modo = 6;
#endif
  if (!have_preset) g_set.preset = preset_guess();
  if (g_set.preset != PRESET_CUSTOM) { int bl = g_set.blur, hb = have_blur; preset_apply(g_set.preset); if (hb) g_set.blur = bl; }
  (void)have_blur; preset_apply(PRESET_PADRAO); g_set.blur = 0; g_set.gfx = 0;   /* (LILFORKgen) lighter graphics always on (boot3 applies them) */
    /* (LILFORKgen) Performance is the only preset: Balanced/Custom from an old config become Performance */
  g_hdr_boot = g_hdr_opt; g_res_boot = g_set.res; g_modo_saved = g_set.modo; g_fluxo_saved = g_set.fluxo; g_saida_boot = g_saida;
  if (g_set.c_fg == g_set.c_menu) g_set.c_fg = (g_set.c_menu + 1) % NCOMBOS;
}
static void settings_save(void) {
  /* (0061) a console crash right after closing the menu left config.txt full of zeros (written but not on disk):
   * write to a .tmp, force it to disk and only then swap (rename is atomic) */
  FILE *c = fopen(CFG_PATH ".tmp", "w");
  if (c) {
    fprintf(c, "frame_gen=%d\npreset_v3=%d\nguard_fx=%d\nmotion_blur=%d\nmodo=%s\nres_pct=%d\nnitidez=%d\nfila_max=%d\nfps_na_tela=%d\natalho_menu=%d\natalho_fg=%d\nfluxo=%d\nlista_ib=%d\nvg_etapa=%d\nhdr_mode=%d\nhdr_guard=%d\nnetwork=%d\n",
            g_set.fg, g_set.preset, g_set.fx, g_set.blur, MODO_CFG[g_modo_saved], RES_VAL[g_set.res], g_set.sharp, g_set.fila, g_set.fps, g_set.c_menu, g_set.c_fg, g_fluxo_saved, g_ib, g_vg_stage, g_hdr_opt, g_hdr_guard, g_network);
    /* (1440p) the file is rewritten whole: the 1440p keys come back as they were (saida only if on) */
    fprintf(c, "saida=%d\n", g_saida);   /* (06/12) always: -1 Auto, 0 4K, 1440, 1080 */
    if (g_nativo >= 0) fprintf(c, "nativo=%d\n", g_nativo);
    if (g_res1440 >= 0) fprintf(c, "res_1440=%d\n", g_res1440);
    if (g_res1080 >= 0) fprintf(c, "res_1080=%d\n", g_res1080);
    if (g_saida_cb >= 0) fprintf(c, "saida_cb=%d\n", g_saida_cb);
    if (g_ui1440 >= 0) fprintf(c, "ui_1440=%d\n", g_ui1440);
    fflush(c); fsync(fileno(c)); fclose(c);
    rename(CFG_PATH ".tmp", CFG_PATH);
  }
}

/* ---- menu text (UTF-8 in the code, Latin-1 on screen) */
static uint8_t g_ui[MH_UI_BYTES];
static void ui_line(int row, int style, const char *utf8) {
  uint8_t *t = g_ui + 64 + row * MH_UI_COLS; int c = 0;
  memset(t, ' ', MH_UI_COLS);
  for (const uint8_t *s = (const uint8_t *)utf8; *s && c < MH_UI_COLS; s++) {
    uint32_t ch = *s;
    if ((ch & 0xe0) == 0xc0 && s[1]) { ch = ((ch & 0x1f) << 6) | (s[1] & 0x3f); s++; }
    else if (ch >= 0x80) continue;
    t[c++] = ch < 256 ? (uint8_t)ch : '?';
  }
  g_ui[64 + MH_UI_ROWS * MH_UI_COLS + row] = (uint8_t)style;
}
/* item: label on the left, value on the right; the selected one gets arrows < value > */
static void ui_item(int row, int sel, const char *label, const char *value) {
  char l[128]; int n = snprintf(l, sizeof l, "   %s", label);
  int vis = 0; for (const char *p = l; *p; p++) if ((*p & 0xc0) != 0x80) vis++;
  int vv = 0; for (const char *p = value; *p; p++) if ((*p & 0xc0) != 0x80) vv++;
  int col = MH_UI_COLS - 3 - vv - (sel ? 4 : 2);
  while (vis < col && n < (int)sizeof l - 1) { l[n++] = ' '; vis++; }
  snprintf(l + n, sizeof l - n, sel ? "< %s >" : "  %s", value);
  ui_line(row, sel ? 2 : 0, l);
}
static void ui_action(int row, int sel, const char *label) {
  char l[96]; snprintf(l, sizeof l, "   %s", label); ui_line(row, sel ? 2 : 0, l);
}

/* two pages: 0 = main, 1 = more settings. Each item has 2 lines of help in the footer (lines 12 and 13). */
enum { IT_FG, IT_GEN, IT_PRESET, IT_ADV, IT_CLOSE, NMAIN };   /* (0025) Report and (0026) Motion blur moved to More settings (both removed in LILFORKgen) */
/* (0026) More settings */
enum { AV_SHARP, AV_RES, AV_NAT, AV_FILA, AV_FPS, AV_CMENU, AV_BACK, NADV };   /* (LILFORKgen) frame gen settings only (lighter graphics always on; no weather/vignette patch) */   /* (1440p) AV_NAT: Native 1440p */
static const char *gen_name(void) { return lossless_ready() ? "Lossless" : "Lossless (missing)"; }   /* (LILFORKgen) o unico gerador */
/* in the menu: only 50% (with a glitch warning) and 60% */
static const char *BLUR_NAME[] = {"Off", "Low", "Medium", "High"};
#define FX_PERF 49u   /* subtitle + zone + no check at all */
#define FX_FULL 23u   /* (0026) Image fixes "Full" = the Balanced ones */
#define FXWORD() (g_hdr_now && (g_hdr_novec || !g_hdr_guard) ? (g_hdr_guard ? (0x40000000u | FX_PERF) : 0x80000000u) : ((uint32_t)g_set.fx))   /* (06/12, user) motion blur removed: bits 8-9 always 0 */   /* HDR: only Performance, no vectors, no blur; hdr_guard=0: plain generator */
static int g_menu_open, g_sel, g_page;
static int g_ovmenu, g_ov_ready, g_ov_dirty;   /* panel menu (modes with Guard): active / image uploaded / redraw */
static char g_h1[64], g_h2[64]; static int g_hwarn;   /* help for the selected item (2 lines) */
static int item_hidden(int page, int i) { return (g_ovmenu && (page ? i == AV_BACK : i == IT_CLOSE)) || (page && i == AV_NAT && !g_ovmenu); }   /* (1440p) Output resolution only in the full menu */
static char g_msg[64];

static void ui_build(void) {
  memset(g_ui, 0, sizeof g_ui);
  *(uint32_t *)g_ui = g_menu_open ? 1u : 0u;
  ((uint32_t *)g_ui)[3] = (uint32_t)g_hdr_now;   /* HDR: the menu panel comes out with reduced brightness */
  ((uint32_t *)g_ui)[2] = (g_ov_ready && g_menu_open) ? 1u : 0u;   /* panel menu: the panel image is already on the GPU */
  ((uint32_t *)g_ui)[12] = FXWORD();   /* Guard switches + motion blur (the shaders read word 12) */
  g_ov_dirty = 1;
  char v[64]; const char *h1 = "", *h2 = "";
  ui_line(0, 5, g_page ? "  LILFORKgen  >  More settings" : "  LILFORKgen");
  ui_line(1, 3, "  60 FPS keeps running behind this menu");
  if (!g_page) {
    const struct preset *pr = &PRESETS[g_set.preset];
    ui_item(3, g_sel == IT_FG, "Frame generation", g_set.fg ? "On" : "Off");
    ui_item(4, g_sel == IT_GEN, "Generator", gen_name());
    ui_item(5, g_sel == IT_PRESET, "Preset", HDR_LIM ? "Performance (HDR)" : pr->name);
    char d[64];
    snprintf(d, sizeof d, "     %s", pr->d1); ui_line(6, 6, d);
    snprintf(d, sizeof d, "     %s", pr->d2); ui_line(7, 6, d);
    ui_action(9, g_sel == IT_ADV, "More settings  >");
    ui_action(10, g_sel == IT_CLOSE, "Save and close");
    switch (g_sel) {
    case IT_FG: h1 = "Turns 30 FPS into 60 FPS."; snprintf(v, sizeof v, "Quick on/off: hold %s", COMBOS[g_set.c_fg].name); h2 = v; break;
    case IT_GEN: h1 = "Lossless: the only generator in LILFORKgen.";
      h2 = lossless_ready() ? "Built from your own Lossless Scaling." : "Missing: copy lossless.pack to /data/lfg/"; break;
    case IT_PRESET: h1 = "Performance: the only preset in LILFORKgen."; h2 = "Lightest: character + subtitle fix."; break;
    case IT_ADV: h1 = "Resolution, lag, FPS counter,"; h2 = "and the menu shortcut."; break;
    case IT_CLOSE: h1 = "Saves your settings and closes this menu."; break;
    }
  } else {
    snprintf(v, sizeof v, "%d%%%s", RES_VAL[g_set.res], g_set.res != g_res_boot ? " (restart)" : "");
    ui_item(3, g_sel == AV_SHARP, "Sharpness", SHARP_NAME[g_set.sharp]);
    ui_item(4, g_sel == AV_RES, "Render resolution", v);
    ui_item(5, g_sel == AV_FILA, "Input lag", g_set.fila == 3 ? "Smoother" : g_set.fila ? "Lower lag" : "Unlimited");
    ui_item(6, g_sel == AV_FPS, "FPS counter", g_set.fps ? "On" : "Off");
    ui_item(7, g_sel == AV_CMENU, "Menu shortcut", COMBOS[g_set.c_menu].name);
    switch (g_sel) {
    case AV_RES: h1 = "Lower = lighter. Needs a game restart.";
      h2 = RES_VAL[g_set.res] <= 50 ? "WARNING: 50% is unstable, visual glitches." : "60% is the recommended value."; break;
    case AV_SHARP: h1 = "Sharpens the image.  4 is the default."; break;
    case AV_FILA: h1 = "Lower lag: faster controls (default)."; h2 = "Smoother: steadier pacing, a bit more lag."; break;
    case AV_FPS: h1 = "Shows the frame rate in the corner."; break;
    case AV_CMENU: h1 = "Hold these buttons to open this menu."; h2 = "L3+R3 options avoid L1+R1 (cheat codes)."; break;
    case AV_NAT: h1 = "1440p (default) or 1080p. No 4K in LILFORKgen."; h2 = "Needs a game restart."; break;
    case AV_BACK: h1 = "Back to the main page."; break;
    }
  }
  { char d[64]; snprintf(d, sizeof d, "  %s", h1); ui_line(12, 6, d); snprintf(d, sizeof d, "  %s", h2); ui_line(13, 6, d); }
  snprintf(g_h1, sizeof g_h1, "%s", h1); snprintf(g_h2, sizeof g_h2, "%s", h2);
  g_hwarn = g_page && g_sel == AV_RES && RES_VAL[g_set.res] <= 50;
  ui_line(14, 3, "  D-pad: select and change  ·  O: close");
  ui_line(15, 4, g_msg[0] ? g_msg : "");
}

/* ---- panel menu: the view (panel rows) from the menu state */
#ifndef LPZ_VERSION
#define LPZ_VERSION "v1.2.1"
#endif
/* (LILFORKgen) the badge shows only the commit ("lilfork-" dropped): the full name ran into the More settings title */
#define MENU_VER (strncmp(LPZ_VERSION, "lilfork-", 8) ? LPZ_VERSION : LPZ_VERSION + 8)
#include "menu_draw.h"
static const char *combo_pretty(int i) {   /* "L1+R1+Right" -> "L1 + R1 + Right" */
  static char b[2][40]; static int k; char *o = b[k ^= 1]; const char *p = COMBOS[i].name; int n = 0;
  for (; *p && n < 36; p++) { if (*p == '+') { o[n++] = ' '; o[n++] = '+'; o[n++] = ' '; } else o[n++] = *p; }
  o[n] = 0; return o;
}
static void menu_view(struct md_view *v) {
  int n = 0; static char val[4][48];
  #define ROW(...) v->r[n++] = (struct md_row){__VA_ARGS__}
  const char *msg = g_msg; while (*msg == ' ') msg++;
  if (!g_page) {
    const struct preset *pr = &PRESETS[PRESET_PADRAO];   /* (LILFORKgen) Performance only: one dot */
    int nvis = 1, kvis = 0;
    ROW(MD_HEADER, 0, 0, 0, 0, 0, 0, "60 FPS keeps running behind this menu", MENU_VER);
    ROW(MD_TOGGLE, g_sel == IT_FG, (uint8_t)g_set.fg, 0, 0, 0, 0, "Frame generation", 0);
    ROW(MD_VALUE, g_sel == IT_GEN, 0, 0, 0, (uint8_t)!lossless_ready(), 0, "Generator", gen_name());   /* cinza: Lossless indisponivel */
    if (HDR_LIM) {   /* HDR: only Performance exists (the other fixes and the blur need the game vectors) */
      ROW(MD_PRESET, g_sel == IT_PRESET, 0, 1, 0, 0, 0, "Performance", 0);
      ROW(MD_DESC, 0, 0, 0, 0, 0, 0, "HDR mode: character + subtitle fix.", 0);
      ROW(MD_DESC, 0, 0, 0, 0, 0, 0, "The only preset in LILFORKgen.", 0);
      ROW(MD_GAP, 0, 0, 40, 0, 0, 0, 0, 0);
    } else {
      ROW(MD_PRESET, g_sel == IT_PRESET, 0, (int8_t)nvis, (int8_t)kvis, 0, 0, pr->name, 0);
      ROW(MD_DESC, 0, 0, 0, 0, 0, 0, pr->d1, 0);
      ROW(MD_DESC, 0, 0, 0, 0, 0, 0, pr->d2, 0);
      ROW(MD_GAP, 0, 0, 24, 0, 0, 0, 0, 0);
    }
    ROW(MD_LINK, g_sel == IT_ADV, 0, 0, 0, 0, 0, "More settings", 0);
    if (*msg) { ROW(MD_HELP, 0, 0, 0, 0, 0, 1, msg, 0); ROW(MD_HELP, 0, 0, 0, 0, 0, 0, "", 0); }
    else { ROW(MD_HELP, 0, 0, 0, 0, 0, 0, g_h1, 0); ROW(MD_HELP, 0, 0, 0, 0, 0, 0, g_h2, 0); }
    ROW(MD_FOOTER, 0, 0, 0, 0, 0, 0, "Close", combo_pretty(g_set.c_menu));
  } else {
    ROW(MD_HEADER, 0, 1, 0, 0, 0, 0, "More settings", MENU_VER);   /* (0026) low header (on = 1) */
    /* (LILFORKgen) no "Image fixes" row: Performance only, its fixes are fixed */
    snprintf(val[1], sizeof val[1], "%s", g_set.sharp ? (char[2]){(char)('0' + g_set.sharp), 0} : "Off");
    ROW(MD_VALUE, g_sel == AV_SHARP, 0, NSHARP - 1, (int8_t)(g_set.sharp - 1), 0, 0, "Sharpness", val[1]);
    snprintf(val[0], sizeof val[0], "%d%%", RES_VAL[g_set.res]);
    if (g_native && g_out_res == 1080) { int nr = RES_VAL[g_set.res] * 2; if (nr > 100) nr = 100; if (g_res1080 >= 50 && g_res1080 <= 100) nr = g_res1080;   /* (1080p) */
      snprintf(val[0], sizeof val[0], "%dx%d", 1920 * nr / 100, 1080 * nr / 100); }
    else if (g_native) { int nr = g_res1440 >= 50 && g_res1440 <= 100 ? g_res1440 : res_native_of(RES_VAL[g_set.res]);   /* (928b7ba) native: the render size */
      snprintf(val[0], sizeof val[0], "%dx%d", 2560 * nr / 100, 1440 * nr / 100); }
    ROW(MD_VALUE, g_sel == AV_RES, 0, 2, (int8_t)(RES_VAL[g_set.res] > 50 ? 1 : 0), 0, (uint8_t)(g_set.res != g_res_boot || RES_VAL[g_set.res] <= 50), "Render resolution", val[0]);
    /* (1440p/1080p) Output resolution: 1440p or 1080p; applies after restarting the game (orange until then) */
    { const char *tv = g_tv_res == 1440 ? "Auto (1440p)" : g_tv_res == 1080 || g_tv_res == 720 ? "Auto (1080p)" : g_tv_res == 2160 ? "Auto (4K)" : "Auto";
      (void)tv; snprintf(val[2], sizeof val[2], "%s%s", g_saida == 1080 ? "1080p" : "1440p", g_saida != g_saida_boot ? " (restart)" : ""); }
    ROW(MD_VALUE, g_sel == AV_NAT, 0, 0, 0, 0, (uint8_t)(g_saida != g_saida_boot), "Output resolution", val[2]);
    ROW(MD_GAP, 0, 0, 24, 0, 0, 0, 0, 0);
    ROW(MD_VALUE, g_sel == AV_FILA, 0, 0, 0, 0, 0, "Input lag", g_set.fila == 3 ? "Smoother" : g_set.fila ? "Lower lag" : "Unlimited");
    ROW(MD_TOGGLE, g_sel == AV_FPS, (uint8_t)g_set.fps, 0, 0, 0, 0, "FPS counter", 0);
    ROW(MD_VALUE, g_sel == AV_CMENU, 0, 0, 0, 1, 0, "Menu shortcut", combo_pretty(g_set.c_menu));
    if (*msg) { ROW(MD_HELP, 0, 0, 0, 0, 0, 1, msg, 0); ROW(MD_HELP, 0, 0, 0, 0, 0, 0, "", 0); }
    else { ROW(MD_HELP, 0, 0, 0, 0, 0, 0, g_h1, 0); ROW(MD_HELP, 0, 0, 0, 0, 0, (uint8_t)g_hwarn, g_h2, 0); }
    ROW(MD_FOOTER, 0, 0, 0, 0, 0, 0, "Back", 0);
  }
  #undef ROW
  v->n = n;
}

/* applies to the game what takes effect right away */
static void apply_live(pid_t pid) {
  /* menu open: frame gen paused (the previous frame is not touched -> the menu does not flicker); back on close */
  int32_t fg = g_set.fg && !g_vg_hold && !g_rb_hold; uint32_t c1 = COMBOS[g_set.c_menu].mask, c2 = COMBOS[g_set.c_fg].mask;
  kernel_proc_copyin(pid, &fg, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, fg_on), 4);
  kernel_proc_copyin(pid, &c1, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, mask_c1), 4);
  kernel_proc_copyin(pid, &c2, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, mask_c2), 4);
  int32_t fila = g_set.fila;
  kernel_proc_copyin(pid, &fila, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, fila_max), 4);
  float sc = SHARP_VAL[g_set.sharp] < 0 ? 0.0f : exp2f(-SHARP_VAL[g_set.sharp]);
  kernel_proc_copyin(pid, &sc, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, rc_scale), 4);
  uint32_t fxw = FXWORD();   /* Guard switches: apply from the start, even without opening the menu */
  kernel_proc_copyin(pid, &fxw, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, ui) + 48, 4);
  uint32_t mo = (uint32_t)g_menu_open;
  kernel_proc_copyin(pid, &mo, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, menu_open), 4);
}
static void ui_push(pid_t pid) {
  ui_build();
  kernel_proc_copyin(pid, g_ui, MH_STATE_ADDR + __builtin_offsetof(struct mh_state, ui), sizeof g_ui);
}

/* changes item 'sel' on page 'page' (button: BT_RIGHT, BT_LEFT or BT_CROSS). Used by the controller and the web page. */
static void menu_change(int page, int sel, uint32_t pressed) {
  int d = (pressed & BT_RIGHT) ? 1 : (pressed & BT_LEFT) ? -1 : (pressed & BT_CROSS) ? 1 : 0;
  if (!d) return;
  g_msg[0] = 0;
  if (!page) switch (sel) {
  case IT_FG: g_set.fg = !g_set.fg; break;
  case IT_GEN:
    if (!lossless_ready() && g_out_res && access("/data/lfg/lossless.pack", R_OK) == 0) snprintf(g_msg, sizeof g_msg, "  Lossless at %dp: make a new lossless.pack", g_out_res);
    else if (!lossless_ready()) snprintf(g_msg, sizeof g_msg, "  Lossless needs your Lossless Scaling files");
    else snprintf(g_msg, sizeof g_msg, "  Lossless is the only generator");   /* (LILFORKgen) */
    break;
  case IT_PRESET: snprintf(g_msg, sizeof g_msg, "  Performance is the only preset"); break;   /* (LILFORKgen) */
  case IT_ADV: if (pressed & (BT_CROSS | BT_RIGHT)) { g_page = 1; g_sel = AV_SHARP; } break;   /* (LILFORKgen) Image fixes and Motion blur are hidden */   /* (0026) HDR: os 2 primeiros ficam escondidos */
  case IT_CLOSE: if (pressed & BT_CROSS) { g_menu_open = 0; settings_save(); } break;
  } else switch (sel) {
  case AV_RES: g_set.res = RES_VAL[g_set.res] == 50 ? 2 : 0;   /* 60% <-> 50% */
    if (g_set.res != g_res_boot) snprintf(g_msg, sizeof g_msg, "  Resolution applies after game restart");
    break;
  case AV_SHARP: g_set.sharp = (g_set.sharp + NSHARP + d) % NSHARP; break;
  case AV_FILA: g_set.fila = g_set.fila == 2 ? 3 : 2; break;
  case AV_FPS: g_set.fps = !g_set.fps; break;
  case AV_NAT: { (void)d; g_saida = g_saida == 1080 ? 1440 : 1080; if (g_saida == 1440) g_nativo = 1; }   /* (LILFORKgen) only 1440p <-> 1080p */   /* (1440p) turns on with the mode table (native); 1080p is always native */
    if (g_saida != g_saida_boot) snprintf(g_msg, sizeof g_msg, "  Output resolution applies after game restart"); break;
  case AV_CMENU: g_set.c_menu = (g_set.c_menu + NCOMBOS + d) % NCOMBOS;
    /* (v1.2.1) the on/off shortcut follows the menu shortcut's family: with L3+R3 for the menu, neither uses L1+R1 */
    if (COMBOS[g_set.c_menu].mask & BT_L3) g_set.c_fg = (COMBOS[g_set.c_menu].mask & BT_RIGHT) ? 8 : 7;
    else if (COMBOS[g_set.c_fg].mask & BT_L3 || g_set.c_fg == g_set.c_menu) g_set.c_fg = g_set.c_menu == 1 ? 0 : 1;
    break;
  case AV_BACK: if (pressed & (BT_CROSS | BT_LEFT)) { g_page = 0; g_sel = IT_ADV; } break;
  }
}

/* ---- controller state machine: called every ~10 ms with the raw buttons (before the mask) */
static uint32_t g_prev_b;
static uint64_t g_hold_menu_ms, g_hold_fg_ms, g_repeat_ms;
static int g_combo_fired;
static void notify(const char *);
static uint32_t g_taps;   /* (0020) buttons seen by the controller hook since the last read (quick tap) */
static void menu_tick(pid_t pid, uint32_t b, uint64_t now_ms, FILE *log) {
  uint32_t cm = COMBOS[g_set.c_menu].mask, cf = COMBOS[g_set.c_fg].mask;
  uint32_t cm2 = (cm & BT_L1) ? (BT_L3 | BT_R3 | BT_RIGHT) : 0;   /* (v1.2.1) second menu shortcut, without L1+R1 */
  static int seen; if (!seen && b && log) { seen = 1; fprintf(log, "controller: buttons arriving (%#x)\n", b); }   /* diagnostics: menu that does not open */
  uint32_t pressed = (b | g_taps) & ~g_prev_b;
  int changed = 0, live = 0;
  /* combinacoes: segurar 400 ms */
  if ((b & cm) == cm || (cm2 && (b & cm2) == cm2)) { if (!g_hold_menu_ms) g_hold_menu_ms = now_ms; }
  else g_hold_menu_ms = 0;
  if ((b & cf) == cf) { if (!g_hold_fg_ms) g_hold_fg_ms = now_ms; }
  else g_hold_fg_ms = 0;
  if (!(b & (cm | cf | cm2))) g_combo_fired = 0;
  if (!g_combo_fired && g_hold_menu_ms && now_ms - g_hold_menu_ms >= 400) {
    g_combo_fired = 1; g_menu_open = !g_menu_open; g_msg[0] = 0; g_page = 0; g_sel = 0;
    if (!g_menu_open) settings_save();
    changed = live = 1;
    if (log) fprintf(log, "menu %s\n", g_menu_open ? "open" : "closed");
  } else if (!g_combo_fired && g_hold_fg_ms && now_ms - g_hold_fg_ms >= 400) {
    g_combo_fired = 1; g_set.fg = !g_set.fg; settings_save();
    changed = live = 1;
    notify(g_set.fg ? "LILFORKgen: 60 FPS ON" : "LILFORKgen: 60 FPS OFF (30 FPS)");
    if (log) fprintf(log, "shortcut: frame gen %d\n", g_set.fg);
  } else if (g_menu_open && !(b & (BT_L1 | BT_R1 | BT_L3 | BT_R3))) {   /* (with the shortcut buttons pressed, no navigation) */
    /* navigation (with repeat when holding up/down) */
    uint32_t nav = pressed;
    if (b & (BT_UP | BT_DOWN)) {
      if (pressed & (BT_UP | BT_DOWN)) g_repeat_ms = now_ms + 350;
      else if (now_ms >= g_repeat_ms) { nav |= b & (BT_UP | BT_DOWN); g_repeat_ms = now_ms + 120; }
    }
    int nit = g_page ? NADV : NMAIN;
    if (nav & BT_UP) { do g_sel = (g_sel + nit - 1) % nit; while (item_hidden(g_page, g_sel)); changed = 1; }
    if (nav & BT_DOWN) { do g_sel = (g_sel + 1) % nit; while (item_hidden(g_page, g_sel)); changed = 1; }
    int d = (pressed & BT_RIGHT) ? 1 : (pressed & BT_LEFT) ? -1 : (pressed & BT_CROSS) ? 1 : 0;
    if (d) { changed = live = 1; menu_change(g_page, g_sel, pressed); }
    if (pressed & BT_CIRCLE) {                         /* O: on the advanced page goes back; on the main page saves and closes */
      if (g_page) { g_page = 0; g_sel = IT_ADV; changed = 1; }
      else { g_menu_open = 0; settings_save(); changed = live = 1; }
    }
    if (!g_menu_open && log) fprintf(log, "menu closed (saved)\n");
  }
  g_prev_b = b;
  if (live) apply_live(pid);
  if (changed) ui_push(pid);
}
