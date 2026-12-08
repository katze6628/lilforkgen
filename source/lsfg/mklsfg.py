"""LILFORKgen - mklsfg: builds lossless.pack, the GPU work list for Lossless + Guard inside the game.

Runs in the LFG Builder (builder/index.html, Python in the browser). The Lossless Scaling (LSFG) passes are those of
lsfg-vk (performance mode, 1 generated frame; lsfg_chain.cpp, lsfg_mipmaps/alpha/beta/gamma/delta/generate.cpp), in the
same order and with the same bindings. The LSFG shaders come from the player's own Lossless.dll (extract.py -> spv/),
compiled for the PS5 by the builder (psbc -> LSFG_PSBC_DIR). LSFG keeps 3 frames (frame_count % 3), so passes that depend
on that history get one variant per history slot h.

The builder runs this three times: LPZ_OUT=1440 and LPZ_OUT=1080 (the parts LILFORKgen uses), then LPZ_OUT='' (the 4K
head, which carries the other two parts through LSFG_EXTRA; the pack format needs it).
"""
import struct, os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from binds import local_size
from spvinfo import info as spv_info

HERE = os.path.dirname(os.path.abspath(__file__))
OUTR = os.environ.get('LPZ_OUT', '')   # '1440', '1080' or '' (4K head)
W, H = {'1440': (2560, 1440), '1080': (1920, 1080)}.get(OUTR, (3840, 2160))   # the game's display buffers
O = lambda x: x * W // 3840                        # a distance in 4K pixels, scaled to this output
FLOW_SCALE = 0.5
C = 2                                              # performance mode: 2 channels
NAME = os.environ.get('LSFG_NAME', 'LP')
cd = lambda a, b: -(-a // b)

# ---- kernels
GEN = os.path.join(HERE, '..', 'gen')
VGDIR = os.path.join(HERE, '..', 'vg', 'out')
PSBCDIR = os.path.expanduser(os.environ.get('LSFG_PSBC_DIR', '~/lpzb/sb2'))
# LILFORKgen's own kernels (FPS counter, menu, Guard): push dwords, binding types
EXTRA = {'overlay': (3, [3]), 'ovmenu': (0, [3, 7, 7]), 'boxcopy': (6, [3, 3]), 'vg_clear': (2, [7, 7, 7]), 'vg_ext': (2, [2, 2, 2, 2, 7]),
         'vg_guard': (2, [0, 2, 2, 2, 2, 2, 2, 7, 7, 3, 7]), 'vg_blur': (2, [2, 2, 7, 7, 3, 2]), 'vg_maska': (2, [0, 2, 2, 2, 7, 7]),
         'vg_maskb': (2, [7]), 'vg_maskc': (2, [7]), 'vg_savedp': (2, [2, 3]), 'reccol': (2, [2, 3])}
# kernels whose code depends on the output size: 1440p/1080p versions (same bindings and push)
SOUT = {k: k + '_' + OUTR for k in ('vg_maska', 'vg_maskb', 'vg_maskc', 'vg_guard', 'vg_blur', 'ovmenu')} if OUTR else {}
for _k, _v in SOUT.items(): EXTRA[_v] = EXTRA[_k]
def kpath(sid, ext): return os.path.join(VGDIR if sid.startswith('vg_') else GEN, '%s.%s' % (sid, ext))
def kernel_info_psbc(sid):   # an LSFG shader compiled by psbc
    code = open(os.path.join(PSBCDIR, '%d.bin' % sid), 'rb').read()
    r1, r2, lds = map(int, open(os.path.join(PSBCDIR, '%d.meta' % sid)).read().split())
    assert (r2 >> 1) & 31 == 3 and not (r2 & 1), (sid, hex(r2))     # user SGPRs: 0, 0, table; no scratch
    ws = struct.unpack('<%dI' % (len(code) // 4), code)
    return dict(sid=sid, code=code, rsrc1=r1, rsrc2=r2, ls=local_size(os.path.join(HERE, 'spv', '%d.spv' % sid)), npush=0, llvm=False,
                scratch=0, psbc=1, movk=sum(1 for x in ws if (x & 0xff80ffff) == 0xb0001234))
def kernel_info(sid):
    if isinstance(sid, int): return kernel_info_psbc(sid)
    d = open(kpath(sid, 'cache'), 'rb').read()                       # our kernels: RADV (LLVM) build with disassembly
    txt = open(kpath(sid, 'txt')).read()
    assert 'Shader disassembly is not supported' not in txt, sid
    code = open(kpath(sid, 'bin'), 'rb').read(); i = d.find(code[:32]); assert i > 0, sid
    base = i - 1320
    w = lambda o: struct.unpack_from('<I', d, o + base)[0]
    dis = txt.split('disasm:', 1)[1]
    assert 'scratch_load' not in dis and 'scratch_store' not in dis, '%s uses flat scratch' % sid
    r1, r2 = w(0xcc), w(0xd0)
    scratch = w(200) if r2 & 1 else 0                                # scratch bytes per wave (spill to a buffer)
    assert (r2 >> 10) & 1 == 0, sid                                  # no TG_SIZE
    assert not (r2 & 1) or (scratch and scratch % 1024 == 0), (sid, scratch)
    npush = EXTRA[sid][0]
    if sid.startswith('vg_'): assert 4 <= (r2 >> 1) & 31 <= 3 + npush, (sid, (r2 >> 1) & 31)   # vg: EW always used (1st push)
    else: assert (r2 >> 1) & 31 == 3 + npush, (sid, (r2 >> 1) & 31)  # user SGPRs: 0, 0, table, push
    return dict(sid=sid, code=code, rsrc1=r1, rsrc2=r2, ls=(8, 8, 1), npush=npush, llvm=True, scratch=scratch)
kernels = []; kidx = {}
def K(sid):
    if not isinstance(sid, int): sid = SOUT.get(sid, sid)
    if sid not in kidx:
        kidx[sid] = len(kernels); kernels.append(kernel_info(sid))
    return kidx[sid]

# ---- images (tiled SW_64KB_R_X: any width works; size in 64 KiB blocks)
FMT_RGBA8, FMT_R8, FMT_RGBA16F, FMT_R32F = 56, 1, 71, 22
BPP = {FMT_RGBA8: 4, FMT_R8: 1, FMT_RGBA16F: 8, FMT_R32F: 4}
BLK = {1: (256, 256), 4: (128, 128), 8: (128, 64)}
images = []
def IMG(w, h, fmt=FMT_RGBA8, lin=False):
    w, h = max(1, w), max(1, h)
    bw, bh = BLK[BPP[fmt]]
    if lin: assert (w * BPP[fmt]) % 256 == 0; size = cd(w * h * BPP[fmt], 0x10000) * 0x10000   # linear
    else: size = cd(w, bw) * cd(h, bh) * 0x10000
    off = sum(im['size'] for im in images)
    images.append(dict(off=off, w=w, h=h, fmt=fmt, size=size, sw=0 if lin else 27)); return len(images) - 1
GAME_PREV, GAME_CUR, GAME_GEN = -1, -2, -3
NULL = IMG(1, 1)                       # black 1x1 image (in place of missing inputs)
OVX, OVY, OVW_, OVH_ = 48, 48, 273, 112                       # FPS counter box
MNX, MNY, MNW_, MNH_ = O(2570), O(340), O(1200), O(1464)      # menu panel: right side (as in ovmenu.comp and menu_draw.h)
SAVE_OV, SAVE_MN = IMG(OVW_, OVH_), IMG(MNW_, MNH_)            # the clean pixels under them
# constants (uniform buffer, 48 bytes each): index -> (timestamp, first_iter, first_iter_s)
CONSTS = [(0.0, 0, 0), (0.5, 0, 0), (0.5, 1, 0), (0.5, 0, 1)]
def CB(ts=0.0, fi=0, fis=0): return ('U', -100 - CONSTS.index((ts, fi, fis)))
# samplers: 0 = black border, 1 = white border, 2 = clamp to edge
SAMP, SAMP_WHITE, SAMP_EDGE = ('P', 0), ('P', 1), ('P', 2)
T = lambda img: ('T', img)
S = lambda img: ('I', img)

# ---- chain resources (lsfg_chain.cpp)
flow_w, flow_h = max(1, int(W * FLOW_SCALE)), max(1, int(H * FLOW_SCALE))
MIPS = 7
mip = [IMG(flow_w >> i, flow_h >> i, FMT_R8) for i in range(MIPS)]
half = lambda e: ((e[0] + 1) >> 1, (e[1] + 1) >> 1)
alpha = []
for i in range(MIPS):
    e1 = half((flow_w >> i, flow_h >> i)); e2 = half(e1)
    a = dict(input=mip[i], e1=e1, e2=e2, temp1=[IMG(*e1) for _ in range(C // 2)], temp2=[IMG(*e1) for _ in range(C // 2)],
             temp3=[IMG(*e2) for _ in range(C)], out=[[IMG(*e2) for _ in range(C)] for _ in range(3)])
    alpha.append(a)
be = alpha[0]['e2']
beta = dict(e=be, temp1=[IMG(*be), IMG(*be)], temp2=[IMG(*be), IMG(*be)],
            out=[IMG(be[0] >> i, be[1] >> i, FMT_R8) for i in range(6)])
gamma, delta = [], []
for i in range(MIPS):
    level = MIPS - 1 - i
    e = alpha[level]['e2']
    gamma.append(dict(level=level, e=e, temp1=[IMG(*e) for _ in range(max(3, C))], temp2=[IMG(*e) for _ in range(C)], out=IMG(e[0], e[1], FMT_RGBA16F)))
    if i >= 4:
        delta.append(dict(level=level, e=e, temp1=[IMG(*e) for _ in range(max(3, C))], temp2=[IMG(*e) for _ in range(C)],
                          out1=IMG(e[0], e[1], FMT_RGBA16F), out2=IMG(e[0], e[1], FMT_RGBA16F)))

# ---- passes. mode: 2 = always (live); 5 + h = only in history variant h; 4 = "game only" list
passes = []
def P(sid, gx, gy, binds, mode=2): passes.append(dict(k=K(sid), gx=gx, gy=gy, binds=binds, mode=mode))
g = lambda n, s: (n + (1 << s) - 1) >> s

# DispatchShared: mipmaps (input = the game's current frame)
P(255, g(flow_w, 6), g(flow_h, 6), [CB(), SAMP, T(GAME_CUR)] + [S(m) for m in mip])
# alpha: stage by stage, all levels
for st in range(4):
    for a in alpha:
        if st == 0: P(290, g(a['e1'][0], 3), g(a['e1'][1], 3), [SAMP, T(a['input'])] + [S(x) for x in a['temp1']])
        elif st == 1: P(291, g(a['e1'][0], 3), g(a['e1'][1], 3), [SAMP] + [T(x) for x in a['temp1']] + [S(x) for x in a['temp2']])
        elif st == 2: P(292, g(a['e2'][0], 3), g(a['e2'][1], 3), [SAMP] + [T(x) for x in a['temp2']] + [S(x) for x in a['temp3']])
        else:
            for h in range(3):
                P(293, g(a['e2'][0], 3), g(a['e2'][1], 3), [SAMP] + [T(x) for x in a['temp3']] + [S(x) for x in a['out'][h]], 5 + h)
# beta
ins = alpha[0]['out']
bx, by = g(be[0], 3), g(be[1], 3)
for h in range(3):
    P(298, bx, by, [SAMP_WHITE] + [T(x) for x in ins[(h + 1) % 3]] + [T(x) for x in ins[(h + 2) % 3]] + [T(x) for x in ins[h]] +
      [S(x) for x in beta['temp1']], 5 + h)
P(299, bx, by, [SAMP] + [T(x) for x in beta['temp1']] + [S(x) for x in beta['temp2']])
P(300, bx, by, [SAMP] + [T(x) for x in beta['temp2']] + [S(x) for x in beta['temp1']])
P(301, bx, by, [SAMP] + [T(x) for x in beta['temp1']] + [S(x) for x in beta['temp2']])
P(302, g(be[0], 5), g(be[1], 5), [CB(0.5), SAMP] + [T(x) for x in beta['temp2']] + [S(x) for x in beta['out']])

# DispatchGeneration (1 generated frame: slot 0, timestamp 0.5)
TS = 0.5
for i, G in enumerate(gamma):
    lv = G['level']; ins = alpha[lv]['out']; flow = beta['out'][min(lv, 5)]
    prev = gamma[i - 1]['out'] if i else NULL
    gx, gy = g(G['e'][0], 3), g(G['e'][1], 3)
    cb = CB(TS, 1 if i == 0 else 0, 0)
    for h in range(3):
        P(280, gx, gy, [cb, SAMP_WHITE, SAMP_EDGE] + [T(x) for x in ins[(h + 2) % 3]] + [T(x) for x in ins[h]] + [T(prev)] +
          [S(x) for x in G['temp1'][:3]], 5 + h)
    P(282, gx, gy, [SAMP] + [T(x) for x in G['temp1'][:3]] + [S(x) for x in G['temp2']])
    P(283, gx, gy, [SAMP] + [T(x) for x in G['temp2']] + [S(x) for x in G['temp1'][:C]])
    P(284, gx, gy, [SAMP] + [T(x) for x in G['temp1'][:C]] + [S(x) for x in G['temp2']])
    P(285, gx, gy, [cb, SAMP, SAMP_EDGE] + [T(x) for x in G['temp2']] + [T(prev), T(flow), S(G['out'])])
    if i < 4: continue
    di = i - 4; D = delta[di]
    flow = beta['out'][lv]
    pg = gamma[i - 1]['out'] if di else NULL
    p1 = delta[di - 1]['out1'] if di else NULL
    p2 = delta[di - 1]['out2'] if di else NULL
    cbd = CB(TS, 0, 1 if di == 0 else 0)
    for h in range(3):
        P(280, gx, gy, [cbd, SAMP_WHITE, SAMP_EDGE] + [T(x) for x in ins[(h + 2) % 3]] + [T(x) for x in ins[h]] + [T(pg)] +
          [S(x) for x in D['temp1'][:3]], 5 + h)
    P(286, gx, gy, [SAMP] + [T(x) for x in D['temp1'][:3]] + [S(x) for x in D['temp2']])
    P(287, gx, gy, [SAMP] + [T(x) for x in D['temp2']] + [S(x) for x in D['temp1'][:C]])
    P(288, gx, gy, [SAMP] + [T(x) for x in D['temp1'][:C]] + [S(x) for x in D['temp2']])
    P(289, gx, gy, [cbd, SAMP, SAMP_EDGE] + [T(x) for x in D['temp2']] + [T(pg), T(flow), S(D['out1'])])
    for h in range(3):
        P(281, gx, gy, [cbd, SAMP_WHITE, SAMP_EDGE] + [T(x) for x in ins[(h + 2) % 3]] + [T(x) for x in ins[h]] + [T(pg), T(p1)] + [S(x) for x in D['temp2'][:C // 2]], 5 + h)
    P(294, gx, gy, [SAMP] + [T(x) for x in D['temp2'][:C // 2]] + [S(x) for x in D['temp1'][:C // 2]])
    P(295, gx, gy, [SAMP] + [T(x) for x in D['temp1'][:C // 2]] + [S(x) for x in D['temp2'][:C // 2]])
    P(296, gx, gy, [SAMP] + [T(x) for x in D['temp2'][:C // 2]] + [S(x) for x in D['temp1'][:C // 2]])
    P(297, gx, gy, [cbd, SAMP, SAMP_EDGE] + [T(x) for x in D['temp1'][:C // 2]] + [T(p2), S(D['out2'])])
# the previous frame (already on screen with counter/menu) is made clean again, only for the generate pass
PB = lambda sx, sy, dx, dy, w, h, src, dst, mode=2: passes.append(dict(k=K('boxcopy'), gx=cd(w, 8), gy=cd(h, 8), binds=[S(src), S(dst)], mode=mode, push=[sx, sy, dx, dy, w, h]))
PB(0, 0, OVX, OVY, OVW_, OVH_, SAVE_OV, GAME_PREV); PB(0, 0, MNX, MNY, MNW_, MNH_, SAVE_MN, GAME_PREV)
# generate: previous, current, motion, details -> the 3rd display buffer
P(256, g(W, 4), g(H, 4), [CB(TS), SAMP, SAMP_EDGE, T(GAME_PREV), T(GAME_CUR), T(gamma[-1]['out']), T(delta[-1]['out1']), T(delta[-1]['out2']), S(GAME_GEN)])
CAPW, CAPH = 1600, 1000
CAPX, CAPY = (W - CAPW) // 2, (H - CAPH) // 2

# ---- Guard: after Lossless' generate, it checks every pixel and fixes only the invented ones, using the game's own
# motion vectors (-20) and depth (-21; -26 the other depth candidate; -22 the HUD layer), found by the injector
MW, MH = 2304, 1296                                    # 60% render resolution (the injector checks the game texture size)
MTW, MTH, MSKH = 288, 162, 832                         # mask grid in 8x8 blocks (vg/common.glsl MTW/MTH)
if OUTR == '1440': MW, MH, MTW, MTH, MSKH = 2560, 1440, 320, 180, 977   # (1080p: the scene fits the 4K grid)
EXTB = IMG(64, 1, FMT_R32F, lin=True)
PREVD = IMG(MW, MH, FMT_R32F)
EWH = [0xEEEE0001, 0xEEEE0002]
Bf = lambda i: ('B', i)
def V(name, binds, w=MW, h=MH):
    passes.append(dict(k=K(name), gx=cd(w, 8), gy=cd(h, 8), binds=binds, mode=2, push=list(EWH)))
DUM = IMG(MW, 8, FMT_R32F, lin=True)               # vg_clear only zeroes the measurements (its first 8 rows)
V('vg_clear', [Bf(DUM), Bf(DUM), Bf(EXTB)], 8, 1)
V('vg_ext', [T(-20), T(-21), T(PREVD), T(-26), Bf(EXTB)])
b = IMG(1024, MSKH, FMT_R32F, lin=True)            # mask in 8x8 blocks: summary, horizontal, vertical
V('vg_maska', [SAMP_EDGE, T(-20), T(-21), T(-22), Bf(EXTB), Bf(b)], MTW, MTH)
V('vg_maskb', [Bf(b)], MTW, MTH)
V('vg_maskc', [Bf(b)], MTW, MTH)
V('vg_guard', [SAMP_EDGE, T(GAME_PREV), T(GAME_CUR), T(-20), T(-21), T(PREVD), T(-22), Bf(b), Bf(EXTB), S(GAME_GEN), ('B', -11)], W, H)   # -11: menu buffer (switches in word 12)
V('vg_blur', [T(-20), T(-22), Bf(EXTB), ('B', -11), S(GAME_GEN), T(-21)], W, H)   # motion blur on the generated frame (bits 8-9 of word 12)
# recording slots (diagnostics), 640x360 each, own memory: whole frame, centre crop, bottom/centre (subtitles), HUD layer, depth
if OUTR == '1080': REC = ((GAME_GEN, 0, 0, 3, 0), (GAME_GEN, 640, 360, 1, 0), (GAME_CUR, 640, 360, 1, 0), (GAME_GEN, 320, 540, 2, 0), (-22, 0, 0, 3, 3), (-21, 0, 0, 3, 2))
elif OUTR == '1440': REC = ((GAME_GEN, 0, 0, 4, 0), (GAME_GEN, 960, 333, 1, 0), (GAME_CUR, 960, 333, 1, 0), (GAME_GEN, 640, 720, 2, 0), (-22, 0, 0, 4, 3), (-21, 0, 0, 4, 2))
else: REC = ((GAME_GEN, 0, 0, 6, 0), (GAME_GEN, 1600, 500, 1, 0), (GAME_CUR, 1600, 500, 1, 0), (GAME_GEN, 1280, 1440, 2, 0), (-22, 1280, 1440, 2, 3), (-21, 0, 0, 4, 2))
CAP = []
for ref, x0, y0, st, md in REC:
    CAP.append(IMG(640, 360, lin=True))
    passes.append(dict(k=K('reccol'), gx=cd(640, 8), gy=cd(360, 8), binds=[T(ref), S(CAP[-1])], mode=2, push=[x0 | (y0 << 16) | (md << 28) | (1 << 31), st], cap=1))

# ---- FPS counter and menu (on the generated and the real frame; and the "game only" list with frame gen off)
OVW, OVH = 9 * 28 + 28 - 7, 2 * 49 + 28 - 14
UIB = ('B', -11)
OVIMG = IMG(1216, 1464, lin=True)                  # menu panel image (1200x1464 RGBA8), sent by the injector
MENU = lambda target, mode=2: P('ovmenu', cd(MNW_, 8), cd(MNH_, 8), [S(target), UIB, ('B', OVIMG)], mode)
P('overlay', cd(OVW, 8), cd(OVH, 8), [S(GAME_GEN)])
MENU(GAME_GEN)
P('overlay', cd(OVW, 8), cd(OVH, 8), [S(GAME_PREV)])          # again on the previous frame (cleaned before generate)
MENU(GAME_PREV)
V('vg_blur', [T(-20), T(-22), Bf(EXTB), ('B', -11), S(GAME_CUR), T(-21)], W, H)   # motion blur on the real frame, after generate used it
PB(OVX, OVY, 0, 0, OVW_, OVH_, GAME_CUR, SAVE_OV); PB(MNX, MNY, 0, 0, MNW_, MNH_, GAME_CUR, SAVE_MN)
P('overlay', cd(OVW, 8), cd(OVH, 8), [S(GAME_CUR)])
MENU(GAME_CUR)
PB(OVX, OVY, 0, 0, OVW_, OVH_, GAME_CUR, SAVE_OV, 4); PB(MNX, MNY, 0, 0, MNW_, MNH_, GAME_CUR, SAVE_MN, 4)
P('overlay', cd(OVW, 8), cd(OVH, 8), [S(GAME_CUR)], 4)
MENU(GAME_CUR, 4)
V('vg_savedp', [T(-21), S(PREVD)])                  # last: this frame's depth, for the next one

# check the bindings against each shader's types
TYPE = {'U': 6, 'P': 0, 'T': 2, 'I': 3, 'B': 7, 'S': 1}
for p in passes:
    sid = kernels[p['k']]['sid']
    got = [TYPE[b[0]] for b in p['binds']]
    if sid in EXTRA: assert got == EXTRA[sid][1], (sid, got); continue
    want = [{'U': 6, 'P': 0, 'T': 2, 'I': 3}[x[0]] for x in spv_info(os.path.join(HERE, 'spv', '%d.spv' % sid))[0]]
    assert got == want, (sid, got, want)

# ---- GPU memory layout
code = bytearray(); koff = []; hipatch = []   # hipatch: the s_movk_i32 that get the high address bits at load time
for k in kernels:
    while len(code) % 256: code += b'\0'
    koff.append(len(code))
    if not k['llvm']:                         # psbc: look for s_movk_i32 sN, 0x1234 in the binary
        ws = struct.unpack('<%dI' % (len(k['code']) // 4), k['code'])
        hits = [j for j, x in enumerate(ws) if (x & 0xff80ffff) == 0xb0001234]
        assert len(hits) == k['movk'], (k['sid'], hits, k['movk'])
        hipatch += [len(code) // 4 + j for j in hits]
        code += k['code']; continue
    dis = open(kpath(k['sid'], 'txt')).read().split('disasm:', 1)[1]; idx = 0
    _n0 = 1 + sum(len(_m.group(1).split()) for _m in (re.search(r';\s*([0-9a-f]{8}(?:\s+[0-9a-f]{8})*)\s*$', _l) for _l in dis.split('s_endpgm')[0].splitlines()[:-1]) if _m)
    COM_REP = _n0 * 4 != len(k['code'])
    for line in dis.splitlines():
        m = re.search(r';\s*([0-9a-f]{8}(?:\s+[0-9a-f]{8})*)\s*$', line)
        if not m:
            rp = re.search(r'\(then repeated (\d+) times\)', line)
            if rp and COM_REP: idx += lastw * int(rp.group(1))
            continue
        lastw = len(m.group(1).split())
        if re.search(r's_movk_i32 s\d+, 0x8000\b', line):
            assert (int(m.group(1).split()[0], 16) & 0xff80ffff) == 0xb0008000
            hipatch.append(len(code) // 4 + idx)
        idx += len(m.group(1).split())
        if 's_endpgm' in line: break
    assert idx * 4 == len(k['code']), (k['sid'], idx * 4, len(k['code']))
    code += k['code']
# LSFG_EXTRA=a.pack,b.pack: the 1440p/1080p parts go inside the code of the 4K head, after the real code; LILFORKgen finds
# them through the header's 'reserved' field
EXTRA_PACKS = [x for x in os.environ.get('LSFG_EXTRA', '').split(',') if x]
EXTRA_REL = 0
if EXTRA_PACKS:
    assert not OUTR, 'LSFG_EXTRA: only in the 4K head'
    while len(code) % 4: code += b'\0'
    EXTRA_REL = len(code)
    for x in EXTRA_PACKS:
        xb = open(x, 'rb').read(); assert xb[:8] == b'LPZPACK1' and struct.unpack_from('<I', xb, 12)[0] in (1440, 1080), x
        code += xb
        while len(code) % 4: code += b'\0'
NPASS = len(passes)
TABLE_SZ = 0x300
NVAR = 3                                   # history variants
L = dict(CODE=0)
L['TABLES'] = cd(len(code), 0x10000) * 0x10000
L['MARK'] = L['TABLES'] + cd(2 * NVAR * NPASS * TABLE_SZ, 0x10000) * 0x10000      # (k, h, pass)
L['CONST'] = L['MARK'] + 0x1000
L['STREAM'] = L['MARK'] + 0x10000
L['UI'] = L['STREAM'] + 8 * 0x8000          # lists: (k, h) = 6 + "game only" k = 2
L['IMAGES'] = cd(L['UI'] + 4096 + 98304, 0x200000) * 0x200000
SCR_WAVE = max(k['scratch'] for k in kernels)            # bytes per wave (0 = no shader spills)
SCR_WAVES = 32 * 36 if SCR_WAVE else 0                 # PS5: 36 CUs (as RADV: 32 waves per CU)
L['SCRATCH'] = cd(L['IMAGES'] + sum(im['size'] for im in images), 0x10000) * 0x10000
L['TOTAL'] = cd(L['SCRATCH'] + SCR_WAVES * SCR_WAVE, 0x200000) * 0x200000

consts = b''.join(struct.pack('<IIIIIIfff III', 0, 0, fi, fis, 0, 0, 1.0 / FLOW_SCALE, ts, 0.5, 0, 0, 0) for ts, fi, fis in CONSTS)
assert len(consts) == 48 * len(CONSTS)

# ---- the pack (LILFORKgen loads it from /data/lfg/lossless.pack)
def al4(b): return b + b'\0' * (-len(b) % 4)
head = struct.pack('<8sII', b'LPZPACK1', 2, int(OUTR or 0))   # reserved = output height (0 = 4K head)
head += struct.pack('<6I', len(kernels), len(images), NPASS, len(hipatch), len(consts), len(code))
head += struct.pack('<7Q', L['TABLES'], L['MARK'], L['CONST'], L['STREAM'], L['UI'], L['IMAGES'], L['TOTAL'])
head += struct.pack('<6i', flow_w, flow_h, NULL, NVAR, TABLE_SZ, int(round(FLOW_SCALE * 100)))
head += struct.pack('<Q4I', L['SCRATCH'], SCR_WAVES, SCR_WAVE, 0, 0)
head += struct.pack('<8i', *((CAP + [0] * 8)[:8])) + struct.pack('<6i', CAPW, CAPH, CAPX, CAPY, 1, 0)
body = b''.join(struct.pack('<9I', koff[i], k['rsrc1'], k['rsrc2'], k['ls'][0], k['ls'][1], k['ls'][2], k['npush'], k['scratch'], k.get('psbc', 0)) for i, k in enumerate(kernels))
body += b''.join(struct.pack('<6I', im['off'], im['size'], im['w'], im['h'], im['fmt'], im['sw']) for im in images)
for p in passes:
    assert len(p['binds']) <= 16
    t = ''.join(b[0] for b in p['binds']).encode(); r = [b[1] for b in p['binds']] + [0] * (16 - len(p['binds'])); pu = (p.get('push', []) + [0] * 6)[:6]
    body += struct.pack('<4B2H16s16h6I', p['k'], p['mode'], len(p['binds']), p.get('cap', 0), p['gx'], p['gy'], t, *r, *[x & 0xffffffff for x in pu])
body += b''.join(struct.pack('<I', x) for x in hipatch)
code_start = len(head) + len(al4(body)) + len(al4(bytes(consts)))
body = al4(body) + al4(bytes(consts)) + al4(bytes(code))
if EXTRA_REL: head = head[:12] + struct.pack('<I', code_start + EXTRA_REL) + head[16:]   # reserved: where the other parts start
with open(os.path.join(HERE, 'lsfg_pipe_%s.pack' % NAME.lower()), 'wb') as pf: pf.write(head + body)
print('pack: %d bytes (header %d)' % (len(head) + len(body), len(head)))
img_total = sum(im['size'] for im in images)
print('kernels', len(kernels), 'code', len(code), 'images', len(images), '%.1f MiB' % (img_total / 2 ** 20), 'passes', NPASS,
      'per frame', sum(1 for p in passes if p['mode'] in (2, 5)), 'consts', len(CONSTS))
print('flow %dx%d' % (flow_w, flow_h), 'layout', {k: hex(v) for k, v in L.items()}, '-> %.1f MiB' % (L['TOTAL'] / 2 ** 20))
