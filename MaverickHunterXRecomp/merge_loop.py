"""Keep the archive decompressor loop on a single native stack frame."""
from pathlib import Path

def merge_loop(path):
    s=path.read_text()
    start=s.index('static void psp_body_00125D70(')
    end=s.index('static void psp_body_00125ED4(',start)
    part=s[start:end]
    if 'case 0x00125ECCu:' in part:
        return
    body=part[:part.index('    /* falls through into the next function */')]
    entries=part[part.index('void psp_func_00125D70('):part.index('/* -----')]
    for label in ('00125E8C','00125ECC'):
        block=part[part.index('L_'+label+': PSP_MARK'):]
        body+=block[:block.index('    /* falls through into the next function */')]
        body=body.replace('    default: break;',f'    case 0x{label}u: goto L_{label};\n    default: break;')
        entries+=f'void psp_func_{label}(void) {{ psp_body_00125D70(0x{label}u); }}\n'
    for label in ('00125ECC','00125D70'):
        call='{ psp_func_'+label+'(); return; }'
        if body.count(call)!=1: raise ValueError(label)
        body=body.replace(call,'goto L_'+label+';')
    path.write_text(s[:start]+body+'    psp_func_00125ED4();\n}\n'+entries+s[end:])

if __name__=='__main__':
    merge_loop(Path('generated/mhx_funcs_123.c'))
