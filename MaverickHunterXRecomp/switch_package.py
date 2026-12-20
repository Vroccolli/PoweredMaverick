"""Link the Switch runtime and keep the user's read-only disc separate."""
from pathlib import Path
import hashlib, re, shutil, subprocess

def shaders(out,dk):
    arrays=[]
    for stage in ('vert','frag','select','intro','rays','glow','movie'):
        binary=out/('mhx.'+stage+'.dksh')
        subprocess.run([dk/'tools/bin/uam.exe','-s','frag' if stage in ('select','intro','rays','glow','movie') else stage,'-o',binary,f'mhx_{stage}.frag' if stage in ('select','intro','rays','glow','movie') else 'mhx.'+stage],check=True)
        code=binary.read_bytes()
        if code[:4]!=b'DKSH': raise ValueError('invalid shader')
        arrays.append('static const unsigned char mhx_'+stage+'[]={'+','.join(map(str,code))+'};')
    (out/'shaders.inc').write_text('\n'.join(arrays)+'\n')

def package(out,dk,cc,flags,objects):
    context = out/'nx_context.o'
    subprocess.run([cc,'-c','nx_context.S','-o',context],check=True)
    ff=Path.home()/'dev/Recompile/ChronicleTwo-PC-Switch/.kazarov/switch/deps/ffmpeg-7.1-5/opt/devkitpro/portlibs/switch'
    dav=ff.parents[4]/'dav1d-1.5.0-1/opt/devkitpro/portlibs/switch'
    subprocess.run([cc,*flags,'-O2','-I'+str(ff/'include'),'-c','nx_atrac.c','-o',out/'nx_atrac.o'],check=True)
    subprocess.run([cc,*flags,'-O2','-I'+str(ff/'include'),'-c','movie.c','-o',out/'movie.o'],check=True)
    objects=objects+[out/'nx_atrac.o',out/'movie.o']
    elf = out/'mhx.elf'
    rsp = out/'link.rsp'
    rsp.write_text('\n'.join(obj.as_posix() for obj in objects+[context]))
    subprocess.run([cc,*flags,'-specs='+str(dk/'libnx/switch.specs'),'-Wl,--gc-sections',
                    '-L'+str(dk/'libnx/lib'),'@'+str(rsp),*['-L'+str(p/'lib') for p in (ff,dav,dk/'portlibs/switch')],
                    '-Wl,--start-group','-ldeko3d','-lavcodec','-lswresample','-lavutil','-ldav1d',
                    '-lz','-lnx','-lm','-Wl,--end-group','-o',elf],check=True)
    rom = out/'romfs'
    rom.mkdir(exist_ok=True)
    image = Path('build/image.bin')
    if image.stat().st_size != 2300176: raise ValueError('Wrong module image')
    shutil.copyfile(image,rom/'image.bin')
    if list(rom.iterdir()) != [rom/'image.bin']: raise ValueError('Unexpected RomFS content')
    nacp = out/'mhx.nacp'
    app = out/'sd/switch/MaverickHunterX'
    app.mkdir(parents=True,exist_ok=True)
    nro = app/'MaverickHunterX.nro'
    subprocess.run([dk/'tools/bin/nacptool.exe','--create','Maverick Hunter X - Native','MHXRecomp','0.4.5',nacp],check=True)
    subprocess.run([dk/'tools/bin/elf2nro.exe',elf,nro,'--icon='+str(dk/'libnx/default_icon.jpg'),
                    '--nacp='+str(nacp),'--romfsdir='+str(rom)],check=True)
    iso = app/'MaverickHunterX.iso'
    expected = re.search(r'DISC_SHA256 "([a-f0-9]+)"',Path('build/disc_config.h').read_text())[1]
    if not iso.exists():
        shutil.copyfile('../Mega Man - Maverick Hunter X (USA).iso',iso)
    with iso.open('rb') as f:
        if hashlib.file_digest(f,'sha256').hexdigest()!=expected: raise ValueError('Wrong SD copy of ISO')
    print(nro.resolve(),nro.stat().st_size,'bytes, ISO verified')
