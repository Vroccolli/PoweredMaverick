"""Build, replay or launch the native Windows game with Vulkan upscaling."""
import argparse
import os
import subprocess
import sys
from pathlib import Path
here = Path(__file__).resolve().parent
sys.path.append(str(here.parents[2] / "PoweredUpNative"))
import native
import pc_intro_review as intro

out = native.local / 'pc-vulkan'
fast = native.local / 'fast'
deps = Path.home()/'dev/Recompile/ChronicleTwo-PC-Switch/.kazarov/windows/deps'
replace = intro.replace

def window(src,test):
    """Keep window ownership, message processing and FPS counters on the game thread."""
    src=replace(src,'#include "../../frame_rate.hpp"', '#include "../../frame_rate.hpp"\n#include "../../pc_present.hpp"')
    src=replace(src,'    ~GameView() {', '    ~GameView() { present_.finish();')
    src=replace(src,'    FrameRate fps_;','    FrameRate fps_;\n    pc_present::Present present_;')
    shown='fps_.presented();'+('++intro::c.shown;' if test else '')
    src=replace(src,'        MSG msg{};', '        if(present_.finish()){'+shown+'}\n        MSG msg{};')
    src=replace(src,'''        pending_frame_ = true;
        InvalidateRect(window_, nullptr, FALSE);
        UpdateWindow(window_);''','''        if(!present_.start(window_,pixels_,[this](HDC dc,RECT area){return blit(dc,area);})){
            pending_frame_ = true;
            InvalidateRect(window_, nullptr, FALSE);
            UpdateWindow(window_);
        }''')
    src=replace(src,'        const int view_width =', '''        bool shown=blit(screen,area);
        if(shown && pending_frame_){'''+shown+'''}
        if(shown)pending_frame_=false;
        EndPaint(window, &paint);
    }
    bool blit(HDC screen,RECT area){
        const int view_width =''')
    i=src.index('            if(shown && pending_frame_)')
    j=src.index('    static LRESULT CALLBACK',i)
    src=src[:i]+'''            return shown;
        }
        return false;
    }

'''+src[j:]
    return src

def build():
    if not all((fast/('intro_'+unit+suffix)).exists() for unit,suffix in [('mesh','.cpp'),('pad_view','.cpp'),('mix_me','.cpp'),('mix_me','.obj')]):
        intro.build()
    out.mkdir(exist_ok=True)
    sdk = Path(os.environ.get('VULKAN_SDK', deps/'vulkan/Vulkan-Headers-vulkan-sdk-1.4.363.0'))
    compiler = sdk/'Bin/glslangValidator.exe'
    if not compiler.exists():
        compiler = deps/'glslang/bin/glslang.exe'
    spv = out/'pc_vulkan.spv'
    subprocess.run([compiler,'-V',here/'pc_vulkan.comp','-o',spv],check=True)
    code=spv.read_bytes()
    (out/'pc_shader.hpp').write_text('alignas(4) inline constexpr unsigned char pc_shader[]={\n'+
        ''.join(','.join(map(str,code[i:i+32]))+',\n' for i in range(0,len(code),32))+'};\n')
    # Expose immutable planned sprites to the uploader without editing the backup.
    host=native.root/'profiles/poweredup/host'
    for name in ['ge_sprite.hpp','ge_fragment.hpp']:
        (out/name).write_text(replace((host/name).read_text(),'private:', 'private:\n    friend struct PcSpriteView;'))
    common = (fast/'pad_view.rsp').read_text().split(' pad_view.cpp')[0]
    common = f'/I"{out}" /I"{here}" /I"{native.here}" /I"{sdk}/include" '+common
    audio=native.local/'switch-full'
    integration=native.root/'local/native-frontier/active-me-v79/integration'
    common+=f' /Dregister_generated_functions=register_poweredup_me_functions /I"{audio}" /I"{integration}"'
    def includes(code):
        for header in ('draw_list.hpp', 'render_scale.hpp', 'switch_live_textures.hpp', 'pc_present.hpp'):
            code=code.replace('../../'+header,header)
        return code
    sources=['../switch-full/live_me.cpp']
    sprite=(fast/'scene_sprite.cpp').read_text()
    sprite=replace(sprite,'#include "ge_sprite.hpp"', '#include "ge_sprite.hpp"\n#include "../../switch_live_textures.hpp"')
    sprite=replace(sprite,'mesh::SamplerCache::capture','mesh::liveImages.capture')
    (fast/'vk_sprite.cpp').write_text('#define POWEREDUP_PC_VULKAN\n'+includes(sprite))
    sources.append('vk_sprite.cpp')
    cmd=(native.here/'window-route.cmd').read_text().split('cl @window_route.rsp')[0]
    cmd=cmd.replace('%~dp0local\\fast',str(fast))
    cmd+='cl @../pc-vulkan/compile.rsp || exit /b 1\ncd ..\n'
    for test,exe in [(False,'VulkanLive'),(True,'VulkanIntro')]:
        link=(native.local/'extended-live.rsp').read_text()
        prefix='intro_' if test else ''
        mix=(fast/(prefix+'mix_me.cpp')).read_text()
        mix=replace(mix,'"me_memory.hpp"','"live_me_memory.hpp"')
        mixname='vk_'+prefix+'mix_me'
        (fast/(mixname+'.cpp')).write_text(mix)
        sources.append(mixname+'.cpp')
        link=replace(link,'fast/mix_me.obj',f'fast/{mixname}.obj fast/live_me.obj')
        link=replace(link,'fast/scene_sprite.obj','fast/vk_sprite.obj')
        for unit in ('mesh','pad_view'):
            src=(fast/(prefix+unit+'.cpp')).read_text()
            if test:
                src='#define PC_VK_REPLAY\nnamespace intro {inline unsigned poll;}\n'+src
                if unit=='pad_view':
                    src=replace(src,'ShowWindow(window_, SW_SHOWNORMAL);','ShowWindow(window_, SW_SHOWNOACTIVATE);')
                    src=replace(src,'++tick;', '++tick; intro::poll=tick;')
            if unit=='mesh':
                src='#define NOMINMAX\n#define POWEREDUP_PC_VULKAN\n'+src
                # Palette reads outside physical VRAM cannot overlap pending writes.
                src=replace(src,'for(const auto&item:work)std::visit',
                    'if(start<0x04200000u && end>0x04000000u)for(const auto&item:work)std::visit')
                src=replace(src,'    for(;count<command_bound;', '    std::pair<unsigned,unsigned> lastRange{};\n    for(;count<command_bound;')
                src=replace(src,'std::any_of(ranges.begin(),ranges.end(),[pc](auto r){return r.first<=pc&&pc+4<=r.second;})',
                    '((lastRange.first<=pc && pc+4<=lastRange.second) || std::any_of(ranges.begin(),ranges.end(),[&](auto r){if(r.first<=pc&&pc+4<=r.second){lastRange=r;return true;}return false;}))')
            else:
                src='#define POWEREDUP_PC_VULKAN\n'+src
                src=replace(src,'        pixels_.resize(width*height*scale*scale);','''        pixels_.resize(width*height*scale*scale);
        if(hd && hd==hires::display.dib[(address-0x04000000)/hires::page]){
            present_.source=hd;
            return;
        }''')
                src=replace(src,'L"Scale",1,settings_', 'L"Scale",3,settings_')
                src=replace(src,'L"Powered Up - Native prototype"', 'L"Powered Up - Vulkan"')
                src=replace(src,'L"Powered Up - F4:','L"Powered Up - Vulkan - F4:')
                src=window(src,test)
            key='vk_'+prefix+unit
            (fast/(key+'.cpp')).write_text(includes(src))
            sources.append(key+'.cpp')
            link=replace(link,'fast/'+unit+'.obj','fast/'+key+'.obj')
        (out/(exe+'.rsp')).write_text(replace(link,'ExtendedLive.exe',exe+'.exe'))
        cmd+='link @pc-vulkan/'+exe+'.rsp || exit /b 1\n'
    (out/'compile.rsp').write_text(common+' /MP4 '+' '.join(sources))
    (out/'build.cmd').write_text(cmd)
    subprocess.run(['cmd.exe','/d','/c',str(out/'build.cmd')],check=True)

def compare_samples():
    """Report differences in visible pixels for packed DIB verification runs."""
    from PIL import Image, ImageChops
    for folder in sorted(out.glob('run-*')):
        for gpu in sorted(folder.glob('gpu-*.rgba')):
            cpu=gpu.with_name('cpu-'+gpu.name[4:])
            size=1440,816
            if gpu.stat().st_size!=1440*816*4 or not cpu.is_file():
                continue
            a=Image.frombytes('RGBA',size,cpu.read_bytes())
            b=Image.frombytes('RGBA',size,gpu.read_bytes(),'raw','BGRA')
            delta=ImageChops.difference(a,b)
            r,g,blue,alpha=delta.split()
            counts=ImageChops.lighter(r,ImageChops.lighter(g,blue)).histogram()
            print(folder.name,gpu.name,'identical RGB pixels',counts[0],
                  'max channel errors',delta.getextrema())
            b.save(gpu.with_suffix('.png'))

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    mode=parser.add_mutually_exclusive_group()
    for flag in ('build','replay','verify','summary','compare'):
        mode.add_argument('--'+flag,action='store_true')
    args=parser.parse_args()
    if args.build:
        build()
    elif args.compare:
        compare_samples()
    elif args.summary:
        intro.review=out
        intro.summarize()
    else:
        test=args.replay or args.verify
        if test:
            os.environ['POWEREDUP_RENDER_SCALE']='3'
        if args.verify:
            os.environ['POWEREDUP_VERIFY_VK']='1'
        native.executables['extended-window']='VulkanIntro' if test else 'VulkanLive'
        sys.argv=[sys.argv[0],'--extended-window']
        sys.exit(native.launch(run_root=out if test else None))
