from pathlib import Path
import re, subprocess
p=Path('build/vile-test')
rsp=Path('build/units.rsp').read_text()
for i in ('009','022'):
    name='mhx_funcs_'+i
    s=Path(f'build/generated/{name}.c').read_text()
    def trace(m):
        return 'combat_watch('+m[1]+', '+m[2]+', '+str(i.lstrip("0"))+');'
    s,n=re.subn(r'psp_write16\((r_\w+) \+ 788, (.*)\);',trace,s)
    assert n
    (p/f'hp{i}.c').write_text('extern void combat_watch(unsigned,unsigned,unsigned);\n'+s)
    rsp=rsp.replace(name+'.obj','')
(p/'hp.rsp').write_text(rsp)
s=(p/'test.c').read_text()
s+=r"""
void combat_watch(unsigned obj,unsigned next,unsigned unit) {
    unsigned hp=psp_read16(obj+788);
    if(ge_done>=2300 && hp>next)
        printf("HP %u unit %u obj %08x type %08x xy %.1f %.1f hp %u to %u\n", ge_done,unit,obj,psp_read32(obj+176),psp_read_f32(obj+44),psp_read_f32(obj+48),hp,next);
    psp_write16(obj+788,(uint16_t)next);
}
"""
(p/'combat.c').write_text(s)
cmd=(p/'test.cmd').read_text().replace('test.exe','combat.exe').replace('/O2','/Od /bigobj').replace(r'vile-test\test.c',r'vile-test\combat.c vile-test\hp009.c vile-test\hp022.c').replace('@units.rsp',r'@vile-test\hp.rsp')
(p/'combat.cmd').write_text(cmd)
subprocess.run([str((p/'combat.cmd').resolve())],check=True)
