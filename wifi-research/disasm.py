import sys
from elftools.elf.elffile import ELFFile
from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM, CS_MODE_THUMB

path, start, end = sys.argv[1], int(sys.argv[2], 16), int(sys.argv[3], 16)
thumb = len(sys.argv) > 4 and sys.argv[4] == 'thumb'

with open(path, 'rb') as f:
    e = ELFFile(f)
    base, off = None, None
    for s in e.iter_segments():
        if s['p_type'] == 'PT_LOAD' and s['p_vaddr'] <= start < s['p_vaddr'] + s['p_filesz']:
            base, off = s['p_vaddr'], s['p_offset']
            break
    assert base is not None, hex(start)
    f.seek(off + (start - base))
    code = f.read(end - start)

md = Cs(CS_ARCH_ARM, CS_MODE_THUMB if thumb else CS_MODE_ARM)
for i in md.disasm(code, start):
    print(f"{i.address:08x}  {i.mnemonic:10s} {i.op_str}")
