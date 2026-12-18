"""Stage the Direct3D renderer alongside the existing GE command parser."""
import re
from pathlib import Path


def configure(src, stage, link):
    native = Path(__file__).parent
    fast = src/'local/fast'
    flags = (fast/'mesh.rsp').read_text().split(' mesh.cpp')[0]
    host = Path(re.search(r'/I"([^"]+poweredup[\\/]host)"', flags)[1])
    # Grant the renderer read access to the prepared draw jobs without changing layout.
    for name in ('ge_sprite.hpp', 'ge_fragment.hpp', 'ge_vram_transaction.hpp'):
        code = (host/name).read_text()
        if name != 'ge_vram_transaction.hpp':
            code = 'namespace poweredup::pcgpu { struct Scene; }\n' + code.replace(
                'private:', 'private:\n    friend struct pcgpu::Scene;')
        (stage/name).write_text(code)
    (stage/'scaled_target.hpp').write_text((src/'scaled_target.hpp').read_text())
    shader = (native/'powered.hlsl').read_text()
    (stage/'shader.hpp').write_text('static const char shader[]=R"HLSL('+shader+')HLSL";\n')
    code = (src/'draw_list.hpp').read_text().replace('#include <execution>',
        '#include <execution>\n#include "pc_gpu.hpp"')
    code = code.replace('if(screen.scale>1){','if(screen.scale>=1){')
    start = code.index('                screen.begin(tx.bytes(),target);')
    end = code.index('    if(target>=0)screen.finish(tx.bytes(),target);',start)
    end = code.index('\n',end)
    code = code[:start]+"""                bool complete=pcgpu::draw(work,tx.bytes(),target);
                if(!complete && screen.scale>1){
                    screen.begin(tx.bytes(),target);
                    switch(screen.scale){
                    case 2:draw_pass<2>(work,screen);break;
                    case 3:draw_pass<3>(work,screen);break;
                    case 4:draw_pass<4>(work,screen);break;
                    }
                    pcgpu::resolve_cpu(tx.bytes(),target);
                    complete=true;
                }
                if(complete){
                    screen.finish(tx.bytes(),target);
                    return;
                }
            } catch(const std::exception& e){
                fprintf(stderr,"Unsupported display surface: %s\\n",e.what());
            }
        }
    }
    // Only lists without a completed high-resolution surface reach this path.
    draw_pass<1>(work,tx);"""+code[end:]
    (stage/'draw_list.hpp').write_text(code)
    mesh=(fast/'mesh.cpp').read_text().replace('../../draw_list.hpp','draw_list.hpp')
    (stage/'gpu_mesh.cpp').write_text('#define NOMINMAX\n'+mesh)
    (stage/'gpu.rsp').write_text(f'/I"{stage}" /I"{native}" /I"{src}" {flags} /Fo"{stage / "gpu_mesh.obj"}" "{stage / "gpu_mesh.cpp"}"')
    if 'fast/mesh.obj' not in link:
        raise ValueError('Missing GE host object')
    return link.replace('fast/mesh.obj',f'"{stage / "gpu_mesh.obj"}" d3d11.lib d3dcompiler.lib dxgi.lib')
