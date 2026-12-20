"""Cross-compile the private US translation and package a libnx application."""
import concurrent.futures, os, subprocess, sys
from pathlib import Path

root = Path(__file__).resolve().parent
os.chdir(root)
dk = Path(os.environ.get('DEVKITPRO','C:/devkitPro'))
if not dk.is_dir(): dk = Path('C:/devkitPro')
os.environ['DEVKITPRO'] = str(dk)
cc = dk/'devkitA64/bin/aarch64-none-elf-gcc.exe'
out = Path('build/nx')
out.mkdir(exist_ok=True)
flags = ['-march=armv8-a+crc+crypto','-mtune=cortex-a57','-mtp=soft','-fPIE','-D__SWITCH__',
         '-std=gnu11','-ffp-contract=off','-fno-strict-aliasing','-fwrapv','-ffunction-sections',
         '-fdata-sections','-fmax-errors=3','-Ibuild/toolkit/include','-Ibuild/generated','-I'+str(dk/'libnx/include')]
from pause_return import restore_pause_return, restore_victory_return
restore_pause_return(Path("build/generated/mhx_funcs_017.c"))
restore_victory_return(Path("build/generated/mhx_funcs_144.c"))
generated = [Path('build')/p for p in Path('build/sources.rsp').read_text().split()]
runtime = [Path('build/toolkit/src')/(s+'.c') for s in ('cpu','mem','dispatch')] + [Path('mhx_vfpu.c')]
headers = list(Path('build/toolkit/include').rglob('*.h')) + list(Path('build/generated').glob('*.h'))
stamp = max(p.stat().st_mtime_ns for p in headers)
def compile_unit(src):
    obj = out/(src.stem+'.o')
    cmd = [cc,*flags,'-O1' if src in generated else '-O2','-c',src,'-o',obj]
    if src in generated and obj.exists() and obj.stat().st_mtime_ns > max(stamp,src.stat().st_mtime_ns):
        return obj
    with obj.with_suffix('.log').open('wb') as log:
        subprocess.run(cmd,stdout=log,stderr=log,check=True)
    return obj

if __name__=='__main__':
    with concurrent.futures.ThreadPoolExecutor(5) as pool:
        objects=[]
        for i,obj in enumerate(pool.map(compile_unit,generated+runtime),1):
            objects.append(obj)
            if i%10==0: print(i,'objects built or current',flush=True)
    if '--core' not in sys.argv:
        from switch_package import package, shaders
        shaders(out,dk)
        package(out,dk,cc,flags,objects+[compile_unit(Path('host.c'))])
