"""Run the developer's fixed input replay with the production GPU mesh and display code."""
from pathlib import Path
import subprocess,os,time,re,sys
base=Path(__file__).resolve().parents[1]
local=base.parent/'PoweredUpNative/local'
stage=base/'local/pu-build'
scale=sys.argv[1] if len(sys.argv)>1 else 'auto'
if scale not in ['1','2','3','4','auto']:raise ValueError(scale)
d=base/'local'/('gpu-'+scale)
d.mkdir(exist_ok=True)
code=(stage/'view.cpp').read_text()
route=next(x for x in (local/'fast/window_route.cpp').read_text().splitlines() if x.startswith('static constexpr unsigned keysAt'))
code='#include <fstream>\n'+route+'\n'+code
code=code.replace('        MSG msg{};', '''        static unsigned tick=0,index=0,mask=0;
        static std::ofstream timing("timing.csv");
        static auto start=FrameRate::Clock::now();
        ++tick;
        if(index<std::size(keysAt) && tick==keysAt[index][0])mask=keysAt[index++][1];
        MSG msg{};''')
code=code.replace('return construction_ ? construction_input(state) : state;',r'''
        timing<<tick<<','<<std::chrono::duration_cast<std::chrono::microseconds>(FrameRate::Clock::now()-start).count()<<','<<dib_.bmiHeader.biWidth<<','<<-dib_.bmiHeader.biHeight<<'\n';
        if(tick==4600){
            if(gpuPage_>=0)pcgpu::capturePage(gpuPage_,pixels_.data());
            std::ofstream("display.bgra",std::ios::binary).write(reinterpret_cast<const char*>(pixels_.data()),pixels_.size()*4);
            runtime.stop("user closed native game window");
        }
        return PadState{mask};''')
assert 'static unsigned tick' in code and 'tick==4600' in code
(stage/'test_view.cpp').write_text(code)
(stage/'test_view.rsp').write_text((stage/'view.rsp').read_text().replace('view.cpp','test_view.cpp').replace('view.obj','test_view.obj'))
link=(local/'window_route_link.rsp').read_text()
link=re.sub(r'/OUT:"[^"]+"',lambda _: '/OUT:"'+(stage/'TestGPU.exe').as_posix()+'"',link)
link=link.replace('fast/mesh.obj',f'"{stage / "gpu_mesh.obj"}" d3d11.lib d3dcompiler.lib dxgi.lib')
link=link.replace('fast/window_route.obj',f'"{stage / "test_view.obj"}"')
(stage/'bench.rsp').write_text(link)
vc=(stage/'build.cmd').read_text().splitlines()[1]
(stage/'bench.cmd').write_text(f'@echo off\n{vc}\ncl @"{stage / "test_view.rsp"}" || exit /b 1\nlink @"{stage / "bench.rsp"}" || exit /b 1\n')
subprocess.run([str(stage/'bench.cmd')],cwd=local,check=True)
r=base/'Cache/ULUS10091'
cmd=[stage/'TestGPU.exe','--elf',r/'main.elf','--evidence',r/'inputs','--services','versions','--thread-mode','enter',
     '--disc',base/'ISOs/PoweredUp.iso','--disc-index',r/'disc-index.tsv','--args-size','0','--args-address','0',
     '--args-file',r/'empty.bin','--thread-stack-out',d/'stack.bin','--uid-seed','276','--me-code',r/'meimg.img',
     '--me-private-data',r/'meimg.img.2','--display-timing','paced','--game-window','native','--session','live-no-save']
with (d/'log').open('wb') as f:
 subprocess.run(cmd,cwd=d,env=dict(os.environ,PATH=str(base/'Runtime/PoweredUp')+';'+os.environ['PATH'],POWEREDUP_RENDER_SCALE=scale,POWEREDUP_WINDOW='1'),stdout=f,stderr=f,timeout=320,check=True)
log=(d/'log').read_text(errors='replace')
print(log[-750:])
rows=[list(map(int,l.split(','))) for l in (d/'timing.csv').read_text().splitlines()]
if len(rows)!=4600 or 'GPU draw 1200:' not in log or 'GPU fallback:' in log:raise SystemExit('Incomplete GPU run')
if scale in ('2','3','4') and not os.getenv('POWEREDUP_LEGACY_DISPLAY'):
 if 'GPU direct display 1000' not in log or 'GPU display fallback:' in log:
  raise SystemExit('Direct HD presentation failed')
 if rows[-1][2:]!=[480*int(scale),272*int(scale)]:
  raise SystemExit('Unexpected final HD resolution')
if (d/'display.bgra').stat().st_size!=4*rows[-1][2]*rows[-1][3]:
 raise SystemExit('Incorrect capture size')
print('Gameplay ms per update:',(rows[-1][1]-rows[3199][1])/1400000)
print('Final resolution',rows[-1][2:])
