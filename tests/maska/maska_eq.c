/* LILFORKgen PC test: vg_maska4 (4 threads per block) gives the same mask as vg_maska (1 thread per block), bit for bit.
 * Runs both compute shaders on a software Vulkan GPU (Mesa lavapipe) with the same made-up game textures (depth with a
 * near "character", motion vectors with slow and fast areas, a sparse HUD layer) and compares the whole mask buffer.
 * Usage: maska_eq old.spv new.spv OUT_W TW TH MREF EW EH RW RH   (RW x RH: the drawn area, dynamic resolution) */
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>

#define CK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { fprintf(stderr, "FAIL %s = %d\n", #x, r_); exit(2); } } while (0)
static VkDevice dev; static VkPhysicalDevice pd; static VkQueue q; static VkCommandPool pool;

static uint32_t memtype(uint32_t bits, VkMemoryPropertyFlags want) {
  VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(pd, &mp);
  for (uint32_t i = 0; i < mp.memoryTypeCount; i++) if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
  fprintf(stderr, "FAIL no memory type\n"); exit(2);
}
struct buf { VkBuffer b; VkDeviceMemory m; void *p; VkDeviceSize n; };
static struct buf mkbuf(VkDeviceSize n, VkBufferUsageFlags u) {
  struct buf r = {0}; r.n = n;
  VkBufferCreateInfo ci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; ci.size = n; ci.usage = u;
  CK(vkCreateBuffer(dev, &ci, 0, &r.b));
  VkMemoryRequirements mr; vkGetBufferMemoryRequirements(dev, r.b, &mr);
  VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; ai.allocationSize = mr.size;
  ai.memoryTypeIndex = memtype(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  CK(vkAllocateMemory(dev, &ai, 0, &r.m)); CK(vkBindBufferMemory(dev, r.b, r.m, 0)); CK(vkMapMemory(dev, r.m, 0, n, 0, &r.p));
  return r;
}
static VkCommandBuffer begin(void) {
  VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO}; ai.commandPool = pool; ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ai.commandBufferCount = 1;
  VkCommandBuffer cb; CK(vkAllocateCommandBuffers(dev, &ai, &cb));
  VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; CK(vkBeginCommandBuffer(cb, &bi)); return cb;
}
static void submit(VkCommandBuffer cb) {
  CK(vkEndCommandBuffer(cb)); VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO}; si.commandBufferCount = 1; si.pCommandBuffers = &cb;
  CK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE)); CK(vkQueueWaitIdle(q)); vkFreeCommandBuffers(dev, pool, 1, &cb);
}
static VkImageView mkimg(VkFormat fmt, int w, int h, const void *px, size_t bpp) {
  VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO}; ci.imageType = VK_IMAGE_TYPE_2D; ci.format = fmt;
  ci.extent = (VkExtent3D){(uint32_t)w, (uint32_t)h, 1}; ci.mipLevels = 1; ci.arrayLayers = 1; ci.samples = VK_SAMPLE_COUNT_1_BIT;
  ci.tiling = VK_IMAGE_TILING_OPTIMAL; ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT; ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  VkImage im; CK(vkCreateImage(dev, &ci, 0, &im));
  VkMemoryRequirements mr; vkGetImageMemoryRequirements(dev, im, &mr);
  VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO}; ai.allocationSize = mr.size; ai.memoryTypeIndex = memtype(mr.memoryTypeBits, 0);
  VkDeviceMemory m; CK(vkAllocateMemory(dev, &ai, 0, &m)); CK(vkBindImageMemory(dev, im, m, 0));
  struct buf st = mkbuf((VkDeviceSize)w * h * bpp, VK_BUFFER_USAGE_TRANSFER_SRC_BIT); memcpy(st.p, px, (size_t)w * h * bpp);
  VkCommandBuffer cb = begin();
  VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER}; b.image = im; b.subresourceRange = (VkImageSubresourceRange){VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED; b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, 0, 0, 0, 1, &b);
  VkBufferImageCopy rg = {0}; rg.imageSubresource = (VkImageSubresourceLayers){VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; rg.imageExtent = ci.extent;
  vkCmdCopyBufferToImage(cb, st.b, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &rg);
  b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, 0, 0, 0, 1, &b);
  submit(cb);
  VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO}; vi.image = im; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = fmt;
  vi.subresourceRange = (VkImageSubresourceRange){VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  VkImageView v; CK(vkCreateImageView(dev, &vi, 0, &v)); return v;
}
static void *readfile(const char *p, size_t *n) {
  FILE *f = fopen(p, "rb"); if (!f) { fprintf(stderr, "FAIL no %s\n", p); exit(2); }
  fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); fseek(f, 0, SEEK_SET); void *b = malloc(*n); if (fread(b, 1, *n, f) != *n) exit(2); fclose(f); return b;
}
static uint32_t rs = 12345; static float rnd(void) { rs = rs * 1664525u + 1013904223u; return (rs >> 8) / 16777216.0f; }

int main(int argc, char **argv) {
  if (argc < 11) { fprintf(stderr, "usage: maska_eq old.spv new.spv OUT_W TW TH MREF EW EH RW RH\n"); return 2; }
  int OW = atoi(argv[3]), TW = atoi(argv[4]), TH = atoi(argv[5]), MREF = atoi(argv[6]), EW = atoi(argv[7]), EH = atoi(argv[8]), RW = atoi(argv[9]), RH = atoi(argv[10]);
  VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO}; app.apiVersion = VK_API_VERSION_1_1;
  VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ici.pApplicationInfo = &app;
  VkInstance inst; CK(vkCreateInstance(&ici, 0, &inst));
  uint32_t n = 1; vkEnumeratePhysicalDevices(inst, &n, &pd); if (!n) { fprintf(stderr, "FAIL no Vulkan device\n"); return 2; }
  float pr = 1; VkDeviceQueueCreateInfo qi = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; qi.queueFamilyIndex = 0; qi.queueCount = 1; qi.pQueuePriorities = &pr;
  VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO}; dci.queueCreateInfoCount = 1; dci.pQueueCreateInfos = &qi;
  CK(vkCreateDevice(pd, &dci, 0, &dev)); vkGetDeviceQueue(dev, 0, 0, &q);
  VkCommandPoolCreateInfo pci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; CK(vkCreateCommandPool(dev, &pci, 0, &pool));

  /* made-up game textures */
  float *mv = malloc((size_t)EW * EH * 8), *dp = malloc((size_t)EW * EH * 4); uint8_t *ui = calloc((size_t)3840 * 2160, 4);
  for (int y = 0; y < EH; y++) for (int x = 0; x < EW; x++) {
    float fx = (float)x / EW, fy = (float)y / EH, d = 0.05f + 0.15f * fy + 0.01f * rnd();          /* ground, farther at the top */
    if (fabsf(fx - 0.5f) < 0.06f && fy > 0.35f && fy < 0.85f) d = 0.7f + 0.05f * rnd();                 /* the character, upright */
    if (fx > 0.2f && fx < 0.3f && fy > 0.8f) d = 0.5f + 0.4f * fy;                                     /* something near, lying down */
    if (rnd() < 0.002f) d = 0.95f;                                                                   /* specks */
    if (x >= RW || y >= RH) d = 0.0f;                                                                /* outside the drawn area */
    dp[(size_t)y * EW + x] = d;
    float s = fx > 0.7f ? 140.0f : 6.0f;                                                             /* a fast area on the right */
    mv[((size_t)y * EW + x) * 2] = (rnd() - 0.5f) * s + (y % 97 == 0 ? -0.0f : 0.0f);
    mv[((size_t)y * EW + x) * 2 + 1] = (rnd() - 0.5f) * s * 0.5f;
    if (rnd() < 0.01f) mv[((size_t)y * EW + x) * 2] = -0.0f;
  }
  for (int y = 0; y < 2160; y++) for (int x = 0; x < 3840; x++) {
    uint8_t *p = ui + ((size_t)y * 3840 + x) * 4;
    if ((x > 200 && x < 900 && y > 1800 && y < 2000) || (x > 3300 && y < 300) || rnd() < 0.0005f) { p[0] = p[1] = p[2] = 200; p[3] = 255; }
    else if (x % 400 < 3 && y > 1000 && y < 1100) { p[1] = 30; p[3] = 4; }                          /* thin, faint strokes */
  }
  VkImageView vmv = mkimg(VK_FORMAT_R32G32_SFLOAT, EW, EH, mv, 8), vdp = mkimg(VK_FORMAT_R32_SFLOAT, EW, EH, dp, 4), vui = mkimg(VK_FORMAT_R8G8B8A8_UNORM, 3840, 2160, ui, 4);
  VkSamplerCreateInfo sci = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO}; sci.magFilter = sci.minFilter = VK_FILTER_NEAREST;
  sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; sci.maxLod = 0;
  VkSampler smp; CK(vkCreateSampler(dev, &sci, 0, &smp));
  struct buf ext = mkbuf(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT); memset(ext.p, 0, 64); ((uint32_t *)ext.p)[0] = (uint32_t)RW; ((uint32_t *)ext.p)[1] = (uint32_t)RH;
  VkDeviceSize rn = ((VkDeviceSize)MREF + 64) * 4;
  struct buf res[2] = {mkbuf(rn, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT), mkbuf(rn, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)};

  VkDescriptorSetLayoutBinding lb[6]; memset(lb, 0, sizeof lb);
  VkDescriptorType ty[6] = {VK_DESCRIPTOR_TYPE_SAMPLER, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                            VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER};
  for (int i = 0; i < 6; i++) { lb[i].binding = (uint32_t)i; lb[i].descriptorType = ty[i]; lb[i].descriptorCount = 1; lb[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT; }
  VkDescriptorSetLayoutCreateInfo lci = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO}; lci.bindingCount = 6; lci.pBindings = lb;
  VkDescriptorSetLayout dsl; CK(vkCreateDescriptorSetLayout(dev, &lci, 0, &dsl));
  VkPushConstantRange pcr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 8};
  VkPipelineLayoutCreateInfo plci = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO}; plci.setLayoutCount = 1; plci.pSetLayouts = &dsl; plci.pushConstantRangeCount = 1; plci.pPushConstantRanges = &pcr;
  VkPipelineLayout pl; CK(vkCreatePipelineLayout(dev, &plci, 0, &pl));
  VkDescriptorPoolSize ps[3] = {{VK_DESCRIPTOR_TYPE_SAMPLER, 2}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 6}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4}};
  VkDescriptorPoolCreateInfo dpci = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO}; dpci.maxSets = 2; dpci.poolSizeCount = 3; dpci.pPoolSizes = ps;
  VkDescriptorPool dpool; CK(vkCreateDescriptorPool(dev, &dpci, 0, &dpool));

  for (int r = 0; r < 2; r++) {
    memset(res[r].p, 0x5a, rn);                         /* the same starting garbage in both */
    size_t sn; void *code = readfile(argv[1 + r], &sn);
    VkShaderModuleCreateInfo smci = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO}; smci.codeSize = sn; smci.pCode = code;
    VkShaderModule sm; CK(vkCreateShaderModule(dev, &smci, 0, &sm));
    VkComputePipelineCreateInfo cpci = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    cpci.stage = (VkPipelineShaderStageCreateInfo){VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm, "main", 0};
    cpci.layout = pl; VkPipeline pipe; CK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, 0, &pipe));
    VkDescriptorSetAllocateInfo dai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO}; dai.descriptorPool = dpool; dai.descriptorSetCount = 1; dai.pSetLayouts = &dsl;
    VkDescriptorSet ds; CK(vkAllocateDescriptorSets(dev, &dai, &ds));
    VkDescriptorImageInfo ii[4] = {{smp, 0, 0}, {0, vmv, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}, {0, vdp, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}, {0, vui, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    VkDescriptorBufferInfo bi[2] = {{ext.b, 0, VK_WHOLE_SIZE}, {res[r].b, 0, VK_WHOLE_SIZE}};
    VkWriteDescriptorSet wr[6]; memset(wr, 0, sizeof wr);
    for (int i = 0; i < 6; i++) { wr[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; wr[i].dstSet = ds; wr[i].dstBinding = (uint32_t)i; wr[i].descriptorCount = 1; wr[i].descriptorType = ty[i];
      if (i < 4) wr[i].pImageInfo = &ii[i]; else wr[i].pBufferInfo = &bi[i - 4]; }
    vkUpdateDescriptorSets(dev, 6, wr, 0, 0);
    VkCommandBuffer cb = begin();
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, 0);
    int32_t push[2] = {EW, EH}; vkCmdPushConstants(cb, pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 8, push);
    vkCmdDispatch(cb, (uint32_t)(TW + 7) / 8, (uint32_t)(TH + 7) / 8, 1);      /* the same groups as the pack's pass */
    submit(cb); free(code);
  }
  /* compare: equal bits, or both zero (min/max of +0 and -0 may pick either: the same value for every reader) */
  const uint32_t *a = res[0].p, *b = res[1].p; size_t nw = (size_t)rn / 4, bad = 0, set = 0, flags[16] = {0};
  for (size_t i = 0; i < nw; i++) {
    if (a[i] != 0x5a5a5a5au) set++;
    if (a[i] != b[i] && !((a[i] & 0x7fffffffu) == 0 && (b[i] & 0x7fffffffu) == 0)) { if (bad < 5) fprintf(stderr, "  word %zu: %08x vs %08x\n", i, a[i], b[i]); bad++; }
  }
  for (int i = 0; i < TW * TH; i++) { float f; memcpy(&f, &a[i * 8 + 7], 4); int k = (int)f; if (k >= 0 && k < 16) flags[k]++; }
  printf("maska OUT_W=%d drawn %dx%d of %dx%d: %zu words written, %zu differ; blocks per mark", OW, RW, RH, EW, EH, set, bad);
  for (int k = 0; k < 16; k++) if (flags[k]) printf(" %d:%zu", k, flags[k]);
  printf("\n");
  return bad != 0 || set < (size_t)TW * TH * 8;
}
