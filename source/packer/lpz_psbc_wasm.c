/* LFG Builder: psbc (SPIR-V -> PS5 GPU code compiler) exposed to the web page (WebAssembly).
 * Same table rule as lpz_psbc_test.c / the injector ("LPZ/psbc"): bindings in order, each at the current position:
 *   U/B (buffer) 16 bytes; I (write image) 32; T (read image) and P (sampler) as a 48-byte "image+sampler".
 * types: the binding types separated by commas (6 = uniform, 0 = sampler, 2 = read image, 3 = write image, other = buffer).
 * Returns the code size (> 0) or a negative number; meta[0..2] = rsrc1, rsrc2, LDS bytes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <emscripten.h>
#include "psbc_compile.h"

static int g_init;
EMSCRIPTEN_KEEPALIVE
int lpz_compile(const unsigned char *spv, int nspv, const char *types, unsigned char *out, int outcap, unsigned *meta) {
  if (!g_init) { psbc_init(); g_init = 1; }
  static PsbcCompileOptions o; memset(&o, 0, sizeof o);
  o.target = PSBC_TARGET_PS5; o.stage = PSBC_STAGE_COMPUTE; o.entrypoint = "main"; o.optimise = true; o.address32_hi = 0x1234;   /* marker: the injector replaces it with the real high address */
  unsigned at = 0, b = 0; const char *s = types;
  while (*s) {
    int t = atoi(s); PsbcDescriptorBinding *d = &o.descriptor_bindings[o.descriptor_binding_count++];
    d->set = 0; d->binding = b++; d->array_size = 1; d->offset = at;
    if (t == 3) { d->type = PSBC_DESCRIPTOR_STORAGE_IMAGE; d->stride = 32; at += 32; }
    else if (t == 0 || t == 2) { d->type = PSBC_DESCRIPTOR_COMBINED_IMAGE_SAMPLER; d->stride = 48; at += 48; }
    else if (t == 6) { d->type = PSBC_DESCRIPTOR_UNIFORM_BUFFER; d->stride = 16; at += 16; }
    else { d->type = PSBC_DESCRIPTOR_STORAGE_BUFFER; d->stride = 16; at += 16; }
    while (*s && *s != ',') s++;
    if (*s == ',') s++;
  }
  PsbcShaderOutput res; memset(&res, 0, sizeof res);
  PsbcResult r = psbc_compile_shader((const uint32_t *)spv, (size_t)nspv, &o, &res);
  if (r != PSBC_RESULT_OK) return -1000 - (int)r;
  unsigned rs1 = 0, rs2 = 0;
  for (unsigned i = 0; i < res.metadata.shader_register_count; i++) {
    if (res.metadata.shader_registers[i].offset == 0x212) rs1 = res.metadata.shader_registers[i].value;
    if (res.metadata.shader_registers[i].offset == 0x213) rs2 = res.metadata.shader_registers[i].value;
  }
  int n = (int)res.machine_code_size;
  if (n > outcap) { psbc_free_output(&res); return -2; }
  memcpy(out, res.machine_code, (size_t)n);
  meta[0] = rs1; meta[1] = rs2; meta[2] = res.metadata.compute_lds_bytes;
  psbc_free_output(&res);
  return n;
}
