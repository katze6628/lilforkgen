# test stand-in for source/lsfg/spvinfo.py: the bindings of each LSFG shader, taken from the real binds.py table
import re
from binds import B
def info(path):
    sid = int(re.search(r'(\d+)\.spv$', path).group(1))
    return ([({6: 'U', 0: 'P', 2: 'T', 3: 'I'}[t], i) for i, t in enumerate(B[sid])],)
