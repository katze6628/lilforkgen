/* LILFORKgen PC test: the launcher's lossless.pack check (source/shared/pack_check.h) on synthetic packs.
 * No Lossless Scaling data is used or stored here. */
#include <stdio.h>
#include <string.h>
#include "../source/shared/pack_check.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static unsigned char buf[4096];
static size_t part(unsigned char *p, uint32_t res, uint32_t code_len) {   /* one part: head + 1 kernel + 1 pass + code */
  struct lp_pack_head h; memset(&h, 0, sizeof h); memcpy(h.magic, LPZ_PACK_MAGIC, 8); h.abi = LPZ_PACK_ABI; h.reserved = res;
  h.nkernels = 1; h.npasses = 1; h.code_len = code_len; memcpy(p, &h, sizeof h);
  size_t n = sizeof h + sizeof(struct lp_kernel) + sizeof(struct lp_pass); memset(p + sizeof h, 0, n - sizeof h + ((code_len + 3) & ~3u));
  return n + ((code_len + 3) & ~3u);
}
static size_t make(int parts, const uint32_t *res) {   /* 4K head whose code holds 4 bytes of code + the parts */
  size_t head = sizeof(struct lp_pack_head) + sizeof(struct lp_kernel) + sizeof(struct lp_pass);
  size_t at = head + 4; for (int i = 0; i < parts; i++) at += part(buf + at, res[i], 4);
  struct lp_pack_head h; memset(&h, 0, sizeof h); memcpy(h.magic, LPZ_PACK_MAGIC, 8); h.abi = LPZ_PACK_ABI;
  h.nkernels = 1; h.npasses = 1; h.code_len = (uint32_t)(at - head); h.reserved = parts ? (uint32_t)(head + 4) : 0; memcpy(buf, &h, sizeof h);
  return at;
}
static int run(size_t n, char *why) { FILE *f = fopen("pack.tmp", "wb"); fwrite(buf, 1, n, f); fclose(f); return lfg_pack_check("pack.tmp", why, 64); }
int main(void) {
  char why[64]; uint32_t both[] = {1440, 1080}, only1440[] = {1440};
  memset(buf, 0, sizeof buf);
  CHECK(run(make(2, both), why) == 1, "pack with 1440p+1080p refused: %s", why);
  CHECK(run(make(0, both), why) == 0 && strstr(why, "old builder"), "4K-only pack accepted or wrong reason: %s", why);
  CHECK(run(make(1, only1440), why) == 0 && strstr(why, "1080p"), "pack without 1080p accepted: %s", why);
  size_t n = make(2, both); buf[0] = 'X'; CHECK(run(n, why) == 0 && strstr(why, "not a Lossless"), "bad magic accepted: %s", why);
  n = make(2, both); CHECK(run(n - 4, why) == 0 && strstr(why, "damaged"), "short pack accepted: %s", why);
  remove("pack.tmp"); CHECK(lfg_pack_check("pack.tmp", why, sizeof why) == 0 && !strcmp(why, "missing"), "missing pack: %s", why);
  printf("pack: %d checks, %d failed\n", checks, fails);
  return fails != 0;
}
