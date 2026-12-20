"""Give C11 compilers prototypes for firmware calls omitted by the emitter."""
import re

def declare_imports(gen):
    imports = gen/'mhx_imports.c'
    text = imports.read_text()
    if 'void psp_hle_call(' not in text:
        imports.write_text('#include <stdint.h>\nvoid psp_hle_call(uint32_t);\n'+text)
    header = (gen/'mhx_funcs.h').read_text()
    for path in gen.glob('mhx_funcs_*.c'):
        body = path.read_text()
        names = sorted(set(re.findall(r'(psp_import_[0-9A-F]{8})\(\);',body)))
        prefix = ''.join(f'void {name}(void);\n' for name in names
                         if name not in header and f'void {name}(' not in body)
        if prefix:
            path.write_text(prefix+body)
