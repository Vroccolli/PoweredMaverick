"""Build the portable Windows host with the project's translated object files."""
from pathlib import Path
import shutil
import subprocess

root = Path(__file__).resolve().parents[1]
src = root.parent / 'MaverickHunterXRecomp'
build = src / 'build'
out = root / 'Runtime/MaverickHunterX'
out.mkdir(parents=True, exist_ok=True)
stage = root / 'local/mhx'
stage.mkdir(parents=True, exist_ok=True)
# The diagnostic host saves a BMP every 30 frames. Disable captures for play.
for header in src.glob('*.h'):
    if header.name != 'disc.h':
        shutil.copyfile(header,stage/header.name)
raster=stage/'raster.h'
marker='static void capture_frame(unsigned offset) {'
assert marker in raster.read_text()
raster.write_text(raster.read_text().replace(marker,marker+' return;'))
host = (src/'host.c').read_text()
a = host.index('    HRSRC res=')
b = host.index('#endif', a)
host = host[:a] + '    load_disc_module();\n' + host[b:]
host = host.replace('#include "disc.h"', '#include "disc.h"\n#include "module.h"')
disc = (src/'disc.h').read_text().replace('_wfopen(DISC_PATH,', r'_wfopen(L"..\\..\\ISOs\\MaverickHunterX.iso",')
assert '_wfopen(DISC_PATH,' not in disc
(stage/'host.c').write_text(host)
(stage/'disc.h').write_text(disc)
shutil.copyfile(root/'native/module.h',stage/'module.h')
# Use the project compiler and libraries without replacing the developer build.
cmd = next(line for line in (src/'link.cmd').read_text().splitlines() if line.startswith('cl '))
cmd = cmd.replace(r'..\host.c', f'/I"{src}" "{stage / "host.c"}"').replace('image.res ', '')
cmd = cmd.replace('/Fe:MaverickHunterX.exe', f'/Fe:"{out / "MaverickHunterX.exe"}"')
cmd = cmd.replace('cl /nologo', f'cl /nologo /Fo"{stage}\\\\'+'"')
(stage/'compile.cmd').write_text('@echo off\n'+next(line for line in (src/'link.cmd').read_text().splitlines() if line.startswith('if not defined'))+'\n'+cmd+'\n')
subprocess.run([str(stage/'compile.cmd')], cwd=build, check=True)
