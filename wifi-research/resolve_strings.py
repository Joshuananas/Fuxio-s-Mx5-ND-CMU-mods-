import sys, struct
from elftools.elf.elffile import ELFFile
from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM

path, start, end = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3], 16)
f = open(path, 'rb')
e = ELFFile(f)
segs = [(s['p_vaddr'], s['p_offset'], s['p_filesz']) for s in e.iter_segments() if s['p_type'] == 'PT_LOAD']

def to_off(v):
    for b, o, sz in segs:
        if b <= v < b + sz:
            return o + (v - b)

def read_str(v):
    o = to_off(v)
    if o is None:
        return None
    f.seek(o)
    out = b''
    while len(out) <= 300:
        c = f.read(1)
        if not c or c == b'\x00':
            break
        out += c
    return out.decode('utf-8', 'replace')

def word(v):
    o = to_off(v)
    if o is None:
        return None
    f.seek(o)
    return struct.unpack('<I', f.read(4))[0]

o = to_off(start)
f.seek(o)
code = f.read(end - start)
md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
lit = {}
for i in md.disasm(code, start):
    if i.mnemonic == 'ldr' and '[pc,' in i.op_str:
        # ldr rX, [pc, #imm] or ldr rX, [pc, #-imm]
        reg = i.op_str.split(',')[0].strip()
        inner = i.op_str.split('[')[1].rstrip(']').strip()
        imm = int(inner.replace('#', '').replace('pc,', '').replace('pc', '').strip(), 0)
        tgt = i.address + 8 + imm
        w = word(tgt)
        if w is not None:
            lit[reg] = (w, tgt)
            print(f"{i.address:08x} {reg} <- [0x{tgt:08x}] = 0x{w:08x}")
    elif i.mnemonic == 'add' and ', pc,' in i.op_str:
        parts = [p.strip() for p in i.op_str.split(',')]
        dst, src = parts[0], parts[2]
        if src in lit:
            w, ltgt = lit[src]
            res = i.address + 8 + w
            s = read_str(res)
            print(f"{i.address:08x} {dst} = pc+0x{w:x} -> 0x{res:08x}  {s!r}".encode('ascii', 'replace').decode())
