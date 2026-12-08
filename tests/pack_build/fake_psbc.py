# writes made-up "compiled" LSFG shaders (fixed random bytes, a few s_movk_i32 0x1234 to patch) for every shader in binds.B
import sys, os, random, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from binds import B
d = sys.argv[1]
for sid in B:
    r = random.Random(sid); n = r.randint(40, 400)
    ws = [r.getrandbits(32) for _ in range(n)]
    for _ in range(r.randint(0, 3)): ws[r.randrange(n)] = 0xb0001234 | (r.randrange(100) << 16)
    open(os.path.join(d, '%d.bin' % sid), 'wb').write(struct.pack('<%dI' % n, *ws))
    open(os.path.join(d, '%d.meta' % sid), 'w').write('%d %d %d\n' % (r.getrandbits(30), 6 | (r.randrange(4) << 7), r.randrange(65536)))
