/* LILFORKgen PC tests: settings and menu logic (source/mihawk/menu_logic.h) compiled for the PC.
 * Run with tests/run.sh. They use a real /data/lfg/config.txt, so run them in CI or a throwaway machine. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <ps5/kernel.h>
#define NO_LSFG
#include "../source/mihawk/state.h"
static void notify(const char *m) { (void)m; }
#include "../source/mihawk/menu_logic.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void write_cfg(const char *text) { FILE *c = fopen(CFG_PATH, "w"); if (!c) { perror(CFG_PATH); exit(2); } fputs(text, c); fclose(c); }
static void reset(void) {   /* defaults as at load */
  g_saida = 1440; g_network =
#ifdef LPZ_OFFLINE
  0;
#else
  1;
#endif
  g_set.modo = 6; g_set.fila =
#ifdef LPZ_STABLE
  3;
#else
  2;
#endif
}

int main(void) {
  mkdir("/data", 0755); mkdir("/data/lfg", 0755);

  /* 1. no config file: defaults */
  remove(CFG_PATH); reset(); settings_load();
  CHECK(g_saida == 1440, "default output %d, want 1440", g_saida);
  CHECK(g_set.modo == 6, "default generator %d, want 6 (Lossless + Guard)", g_set.modo);
#ifdef LPZ_STABLE
  CHECK(g_set.fila == 3, "stable profile frame queue %d, want 3", g_set.fila);
#endif
#ifdef LPZ_OFFLINE
  CHECK(g_network == 0, "offline build network %d, want 0", g_network);
#endif

  /* 2. old values are mapped into the LILFORKgen scope */
  const struct { const char *cfg; int saida; } out[] = {{"saida=0\n", 1440}, {"saida=-1\n", 1440}, {"saida=2160\n", 1440}, {"saida=1440\n", 1440}, {"saida=1080\n", 1080}};
  for (size_t i = 0; i < sizeof out / sizeof *out; i++) { write_cfg(out[i].cfg); reset(); settings_load(); CHECK(g_saida == out[i].saida, "%s-> %d, want %d", out[i].cfg, g_saida, out[i].saida); }
  const char *modes[] = {"modo=mihawk\n", "modo=mihawkguard\n", "modo=lossless\n", "modo=guard\n", "modo=captura\n"};
  for (size_t i = 0; i < sizeof modes / sizeof *modes; i++) { write_cfg(modes[i]); reset(); settings_load(); CHECK(g_set.modo == 6, "%s-> generator %d, want 6", modes[i], g_set.modo); }
#ifdef LPZ_OFFLINE
  write_cfg("network=1\n"); reset(); settings_load(); CHECK(g_network == 0, "offline: network=1 in config turned the network on");
#endif
  write_cfg("res_pct=67\n"); reset(); settings_load(); CHECK(RES_VAL[g_set.res] <= 60, "res_pct=67 kept %d%% (crashes the game)", RES_VAL[g_set.res]);

  /* 2b. Performance is the only preset: Balanced (0) and Custom (2) from an old config become Performance */
  for (int pv = 0; pv < 3; pv++) { char cfg[32]; snprintf(cfg, sizeof cfg, "preset_v3=%d\nguard_fx=23\n", pv); write_cfg(cfg); reset(); settings_load();
    CHECK(g_set.preset == PRESET_PADRAO && g_set.fx == (int)FX_PERF && g_set.blur == 0, "preset_v3=%d -> preset %d fx %d blur %d, want Performance", pv, g_set.preset, g_set.fx, g_set.blur); }
  menu_change(0, IT_PRESET, BT_RIGHT); CHECK(g_set.preset == PRESET_PADRAO, "preset changed in the menu to %d", g_set.preset);
  for (int it = 0; it < NADV; it++) menu_change(1, it == AV_NAT || it == AV_CMENU || it == AV_BACK ? AV_FPS : it, BT_RIGHT);   /* no row changes the image fixes */
  CHECK(g_set.fx == (int)FX_PERF && g_set.preset == PRESET_PADRAO, "a More settings row changed the preset: fx %d preset %d", g_set.fx, g_set.preset);
  { struct md_view v; g_page = 1; g_ovmenu = 1; menu_view(&v); int bad = 0;
    for (int r = 0; r < v.n; r++) if (v.r[r].label && (strstr(v.r[r].label, "Report") || strstr(v.r[r].label, "Image fixes") || strstr(v.r[r].label, "HDR")
        || strstr(v.r[r].label, "graphics") || strstr(v.r[r].label, "Vignette") || strstr(v.r[r].label, "weather"))) bad = 1;
    CHECK(!bad, "More settings still shows a row that is not about frame gen"); g_page = 0; }
  write_cfg("gfx_leve=0\n"); reset(); settings_load(); CHECK(g_set.gfx == 0, "gfx_leve=0 in an old config turned lighter graphics off");

  /* 3. save -> load keeps the choices */
  remove(CFG_PATH); reset(); settings_load();
  g_saida = 1080; g_set.fila = 3; g_set.fps = 1; settings_save();
  reset(); g_set.fps = 0; settings_load();
  CHECK(g_saida == 1080 && g_set.fila == 3 && g_set.fps == 1, "round trip: saida %d fila %d fps %d", g_saida, g_set.fila, g_set.fps);
  { FILE *c = fopen(CFG_PATH, "r"); char buf[4096] = {0}; size_t n = c ? fread(buf, 1, sizeof buf - 1, c) : 0; if (c) fclose(c);
    CHECK(n > 0, "config.txt empty after save");
    CHECK(!strstr(buf, "id="), "config.txt contains an ID");
    CHECK(!strstr(buf, "weather_fix") && !strstr(buf, "no_vignette") && !strstr(buf, "gfx_leve"), "config.txt still has weather/vignette/graphics keys"); }

  /* 4. menu: Output resolution only toggles 1440p <-> 1080p, Generator never leaves Lossless */
  g_saida = 1440;
  for (int k = 0; k < 6; k++) { menu_change(1, AV_NAT, BT_RIGHT); CHECK(g_saida == 1440 || g_saida == 1080, "output became %d", g_saida); }
  menu_change(1, AV_NAT, BT_RIGHT); int a = g_saida; menu_change(1, AV_NAT, BT_LEFT); CHECK(a != g_saida, "output did not toggle");
  g_has_lsfg = 1; g_set.modo = 6;
  for (int k = 0; k < 4; k++) { menu_change(0, IT_GEN, BT_RIGHT); CHECK(g_set.modo == 6, "generator changed to %d", g_set.modo); }

  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}
