"""Extracts the machine code (hex of the ';' lines) from the disasm section of RADV_DEBUG=shaders.
The disassembler shortens repeated identical instructions: "(then repeated N times)" - the previous instruction is repeated N times
(without this the code comes out with instructions missing and the jumps across that spot land in the wrong place)."""
import sys, re, struct
lines = open(sys.argv[1]).read().split("disasm:", 1)[1].splitlines()
out = bytearray(); last = b""
for l in lines:
    m = re.search(r";\s*([0-9a-f]{8}(?:\s+[0-9a-f]{8})*)\s*$", l)
    if m:
        last = b"".join(struct.pack("<I", int(w, 16)) for w in m.group(1).split()); out += last
    else:
        r = re.search(r"\(then repeated (\d+) times\)", l)
        if r: out += last * int(r.group(1))
    if "s_endpgm" in l: break
open(sys.argv[2], "wb").write(out)
print(len(out), "bytes")
