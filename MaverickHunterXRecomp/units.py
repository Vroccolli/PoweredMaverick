import re
from pathlib import Path
header=Path('generated/mhx_funcs.h').read_text()
n=int(re.search(r'(\d+) recompiled functions',header)[1])
units=['mhx_funcs_%03d'%i for i in range((n+63)//64)]
Path('units.rsp').write_text(' '.join(u+'.obj' for u in units))
Path('sources.rsp').write_text(' '.join('generated/'+u+'.c' for u in units+['mhx_register','mhx_imports']))
# Redirect every generated placeholder to its firmware import, including indirect calls.
import struct
image=Path('image.bin').read_bytes()
mapping={}
for off in range(0x1a166c,0x1a1810,20):
    _,_,_,words,variables,count,nids,stubs=struct.unpack_from('<IHHBBHII',image,off)
    if words!=5 or variables: raise ValueError('stub layout')
    for i in range(count):
        mapping[stubs+i*8]=struct.unpack_from('<I',image,nids+i*4)[0]
if set(mapping)!=set(range(0x1a10b0,0x1a1650,8)): raise ValueError('import table')
gen=Path('generated')
imp=(gen/'mhx_imports.c').read_text()
for a,nid in mapping.items():
    if f'void psp_import_{a:08X}(' in imp and f'psp_import_{a:08X}(void) {{ PSP_ENTER(0x{a:08X}u); psp_hle_call(0x{nid:08X}u); }}' not in imp:
        raise ValueError(hex(a))
(gen/'mhx_imports.c').write_text('#include "mhx_funcs.h"\n'+''.join(
    f'void psp_import_{a:08X}(void) {{ PSP_ENTER(0x{a:08X}u); psp_hle_call(0x{nid:08X}u); }}\n' for a,nid in mapping.items()))
for unit in units:
    path=gen/(unit+'.c')
    s=path.read_text()
    def replace(m):
        a=m[1]
        if int(a,16) not in mapping: return m[0]
        return f'void psp_func_{a}(void) {{ psp_import_{a}(); }}'
    updated=re.sub(r'static void psp_body_([0-9A-F]{8})\(uint32_t _entry\) \{.*?\nvoid psp_func_\1\(void\) \{[^\n]*\}',replace,s,flags=re.S)
    if updated!=s: path.write_text(updated)
Path('imports.inc').write_text(''.join(f'extern void psp_import_{a:08X}(void); psp_register(0x{a:08X},psp_import_{a:08X});\n' for a in mapping))
from declare_imports import declare_imports
declare_imports(gen)


from merge_loop import merge_loop
merge_loop(gen/'mhx_funcs_123.c')
from lower_moves import lower_moves
lower_moves()
from tail_loops import lower_loops
lower_loops()

from pause_return import restore_pause_return, restore_victory_return
restore_pause_return(Path("generated/mhx_funcs_017.c"))
restore_victory_return(Path("generated/mhx_funcs_144.c"))
