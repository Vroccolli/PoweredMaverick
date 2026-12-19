"""Link the existing relative-save Windows campaign with an adaptive game view."""
from pathlib import Path
import re
import gpu_build
import subprocess

root=Path(__file__).resolve().parents[1]
src=root.parent/'PoweredUpNative'
local=src/'local'
fast=local/'fast'
out=root/'Runtime/PoweredUp'
stage=root/'local/pu-build'
stage.mkdir(parents=True,exist_ok=True)
code=(fast/'pad_view.cpp').read_text()
def patch(old,new):
    global code
    if code.count(old)!=1:
        raise ValueError(old)
    code=code.replace(old,new)

code=code.replace('#include "../../', '#include "')
patch('#include "frame_rate.hpp"', '#include "frame_rate.hpp"\n#include "auto_scale.hpp"')
# Keep Windows scanout conversion off the scalar per-pixel hot path.
a=code.index('            for (int x = 0; x < width*scale; ++x)')
b=code.index('\n            }',a)+len('\n            }')
code=code[:a]+"""            for(int x=0;x<width*scale;x+=4){
                auto c=_mm_loadu_si128((const __m128i*)(row+x*4));
                auto g=_mm_and_si128(c,_mm_set1_epi32(0xff00));
                auto r=_mm_slli_epi32(_mm_and_si128(c,_mm_set1_epi32(255)),16);
                auto b=_mm_and_si128(_mm_srli_epi32(c,16),_mm_set1_epi32(255));
                _mm_storeu_si128((__m128i*)(pixels_.data()+y*width*scale+x),
                                 _mm_or_si128(g,_mm_or_si128(r,b)));
            }"""+code[b:]
code='#include <emmintrin.h>\n'+code
patch('    FrameRate fps_;','    FrameRate fps_;\n    AutoScale adaptive_;')
patch('        resolution(overrideScale?', '''        adaptive_.enabled=overrideScale && std::string(overrideScale)=="auto";
        resolution(adaptive_.enabled?3:overrideScale?''')
patch('        hires::display.select(scale);','''        if(save) adaptive_.enabled=false;
        hires::display.select(scale);''')
patch('        if(!saved)title+=', '''        if(adaptive_.enabled)title+=L" - Auto";
        if(!saved)title+=''')
patch('        pending_frame_ = true;', '''        const int chosen=adaptive_.next(hires::display.scale,dib_.bmiHeader.biWidth>width);
        if(chosen!=hires::display.scale)resolution(chosen,false);
        pending_frame_ = true;''')
patch('#include <windows.h>', '''#include <windows.h>
namespace poweredup::pcgpu {
int pageFor(unsigned);
void capturePage(int,unsigned*);
bool showPage(HWND,int,unsigned,unsigned,float,bool,unsigned*);
}''')
patch('    FrameRate fps_;','    FrameRate fps_;\n    int gpuPage_=-1;')
patch('        if (surface.address == 0)', '        gpuPage_=-1;\n        if (surface.address == 0)')
patch('        pixels_.resize(width*height*scale*scale);','''        pixels_.resize(width*height*scale*scale);
        gpuPage_=hd?pcgpu::pageFor(address):-1;
        if(gpuPage_>=0)return;''')
patch('        GetClientRect(window, &area);','''        GetClientRect(window, &area);
        if(gpuPage_>=0 && area.right && area.bottom){
            if(pcgpu::showPage(window,gpuPage_,area.right,area.bottom,float(fps_.rate),fps_.visible,pixels_.data())){
                if(pending_frame_)fps_.presented();
                pending_frame_=false;
                EndPaint(window,&paint);
                return;
            }
            gpuPage_=-1;
        }''')
(stage/'view.cpp').write_text(code)
opts=(fast/'pad_view.rsp').read_text().split(' pad_view.cpp')[0]
opts+=f' /I"{src}" /I"{root / "native"}" /Fo"{stage / "view.obj"}" "{stage / "view.cpp"}"'
(stage/'view.rsp').write_text(opts)
link=(local/'ending_AllCharacters.rsp').read_text()
old_output=Path(re.search(r'/OUT:"([^"]+)"',link)[1])
objects=old_output.parent.parent/'objs'
link=link.replace(old_output.as_posix(),str(stage/'PoweredUp.exe'))
link=link.replace('fast/pad_view.obj',f'"{stage / "view.obj"}"')
for kind in ['main','imports','service']:
    name=f'ending_roster_{kind}.obj'
    if (local/name).exists():
        continue
    if not (objects/name).is_file():
        raise FileNotFoundError(name)
    link=re.sub(r'(?:"[^"\n]*'+re.escape(name)+r'"|'+re.escape(name)+r')',
                lambda m: '"'+(objects/name).as_posix()+'"',link)
link=gpu_build.configure(src,stage,link)
(stage/'link.rsp').write_text(link)
vc=next(line for line in (src.parent/'MaverickHunterXRecomp/link.cmd').read_text().splitlines() if line.startswith('if not defined'))
(stage/'build.cmd').write_text(f'@echo off\n{vc}\ncl @"{stage / "gpu.rsp"}" || exit /b 1\ncl @"{stage / "view.rsp"}" || exit /b 1\nlink @"{stage / "link.rsp"}" || exit /b 1\n')
subprocess.run([str(stage/'build.cmd')],cwd=local,check=True)
out.mkdir(parents=True,exist_ok=True)
(stage/'PoweredUp.exe').replace(out/'PoweredUp.exe')
