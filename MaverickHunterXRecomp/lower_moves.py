"""Lower verified CC0 conditional moves missing from the emitter."""
from pathlib import Path
import struct
import re

def lower_moves():
    image=Path('image.bin').read_bytes()
    count=0
    def move(m):
        nonlocal count
        word=struct.unpack_from('<I',image,int(m[1],16))[0]
        if word>>16 != 0xd2a0:
            raise ValueError(f'Unsupported conditional move {word:08x}')
        lanes=1+((word>>7)&1)+((word>>14)&2)
        count+=1
        return f'mhx_vcmovt0({word&127},{(word>>8)&127},{lanes});'
    for path in Path('generated').glob('mhx_funcs_*.c'):
        s=path.read_text()
        if '"vcmov"' in s:
            s=re.sub(r'psp_unimplemented\(0x([0-9A-F]{8})u, "vcmov"\);',move,s)
            path.write_text('extern void mhx_vcmovt0(unsigned,unsigned,int);\n'+s)
        else:
            count+=s.count('    mhx_vcmovt0(')
    if count!=7: raise ValueError(count)

if __name__=='__main__':
    lower_moves()
