# test stand-in for source/lsfg/binds.py: the real binding table, and a made-up local size (no Lossless.dll here)
import os, re
exec(open(os.environ['LFG_REAL_LSFG'] + '/binds.py').read())
def local_size(path):
    sid = int(re.search(r'(\d+)\.spv$', path).group(1)); return (8 + sid % 3 * 8, 8, 1)
