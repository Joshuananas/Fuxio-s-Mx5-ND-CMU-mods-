import sys
from elftools.elf.elffile import ELFFile
import struct

path = sys.argv[1]
addrs = [int(a, 16) for a in sys.argv[2:]]
f = open(path, 'rb')
e = ELFFile(f)
segs = [(s['p_vaddr'], s['p_offset'], s['p_filesz']) for s in e.iter_segments() if s['p_type'] == 'PT_LOAD']

def to_off(v):
    for b, o, sz in segs:
        if b <= v < b + sz:
            return o + (v - b)
    return None

def read_str(v):
    o = to_off(v)
    if o is None:
        return None
    f.seek(o)
    out = b''
    while True:
        c = f.read(1)
        if not c or c == b'\x00' or len(out) > 300:
            break
        out += c
    return out.decode('utf-8', 'replace')

for a in addrs:
    o = to_off(a)
    f.seek(o)
    lit = struct.unpack('<I', f.read(4))[0]
    # literal is offset relative to pc at the add instruction -> show both raw and as addr
    print(f"{a:08x}: literal=0x{lit:08x}")
