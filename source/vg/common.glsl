// Frame gen with the game's vectors (vg). Shared by all passes.
// Game texture (vectors/depth): EW x EH (push). Area drawn in this frame (dynamic resolution):
// EXT[0] x EXT[1] (measured by the vg_ext pass). Game vectors: in EW x EH pixels, from the current frame to the previous one.
#extension GL_EXT_samplerless_texture_functions : require
#ifndef VG_OWN_LOCAL_SIZE   /* (LILFORKgen) vg_maska4 has its own */
layout(local_size_x = 8, local_size_y = 8) in;
#endif
layout(push_constant) uniform Params { int EW, EH; } pc;
const float T = 0.5;   // moment of the generated frame (0 = previous, 1 = current)
// Output (the game's display buffers): 3840x2160 unless compiled for another swapchain (-DOUT_W=2560 -DOUT_H=1440).
// OSI/OSF scale a distance given in 4K output pixels to this output (constants: the 4K build compiles to the same SPIR-V).
// The game's HUD layer stays 3840x2160 at a 1440p swapchain (its post/UI still run at 4K): the 4K build reads it at the
// output pixel, the others map the output pixel onto it by its own size.
#ifndef OUT_W
#define OUT_W 3840
#define OUT_H 2160
#endif
#define OSI(x) ((x) * OUT_W / 3840)
#define OSF(x) ((x) * float(OUT_W) / 3840.0)
// 8x8-block mask of the drawn area (vg_maska/b/c -> vg_guard): grid, and where its planes live in the mask buffer
// (summary, horizontal pass, final mask, reference depth). The 1440p pipes take render sizes up to 2560x1440.
#if OUT_W != 2560   /* 4K and 1080p (scene up to 2304x1296): the 4K grid */
#define MTW 288
#define MTH 162
#define MB1 400000
#define MB2 800000
#define MREF 850000
#else
#define MTW 320
#define MTH 180
#define MB1 470000
#define MB2 940000
#define MREF 1000000
#endif
