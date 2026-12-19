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
    # Keep one validated range across sequential commands. Recheck after jumps
    # outside the range, and never batch across an ownership or command limit.
    start=mesh.index('    for(;count<command_bound;++count)')
    end=mesh.index('        const auto word=memory.aot_load32',start)
    mesh=mesh[:start]+"""    std::pair<unsigned,unsigned> region{};
    for(;count<command_bound;++count) {
        word_read=false;
        auto next_pc=pc+4;
        if(pc<region.first || next_pc>region.second){
            auto it=std::find_if(ranges.begin(),ranges.end(),[&](auto r){
                return r.first<=pc && next_pc<=r.second;
            });
            require(it!=ranges.end(),"GE list outside owned readable memory");
            region=*it;
        }
        require(memory.contains(unsigned(pc),4),"GE list outside owned readable memory");
"""+mesh[end:]
    start=mesh.index('        if(op==0x0b){',start)
    mesh=mesh[:start]+"""        if(op==0x2b || op==0x3b || op==0x3d || op==0x3f || op==0x41){
            // Preserve the scalar cursor, register and diagnostic counters.
            auto load=[&](auto& matrix){
                unsigned i=next.commands[op-1]&0xffffff;
                unsigned value=word;
                for(;;){
                    require(i<matrix.size(),"GE matrix cursor outside admitted storage");
                    matrix[i++]=value<<8;
                    ++count;++next.command_count;pc+=4;
                    if(i==matrix.size() || count==command_bound || pc+4>region.second ||
                       !memory.contains(unsigned(pc),4))break;
                    value=memory.aot_load32(unsigned(pc));
                    if((value>>24)!=op)break;
                }
                next.commands[op-1]=((op-1)<<24)|i;
                next.commands[op]=op<<24;
            };
            switch(op){
                case 0x2b:load(next.bone);break;
                case 0x3b:load(next.world);break;
                case 0x3d:load(next.view);break;
                case 0x3f:load(next.projection);break;
                case 0x41:load(next.texture);break;
            }
            --count;
            continue;
        }
"""+mesh[start:]
    (stage/'gpu_mesh.cpp').write_text('#define NOMINMAX\n'+mesh)
    (stage/'gpu.rsp').write_text(f'/I"{stage}" /I"{native}" /I"{src}" {flags} /Fo"{stage / "gpu_mesh.obj"}" "{stage / "gpu_mesh.cpp"}"')
    if 'fast/mesh.obj' not in link:
        raise ValueError('Missing GE host object')
    return link.replace('fast/mesh.obj',f'"{stage / "gpu_mesh.obj"}" d3d11.lib d3dcompiler.lib dxgi.lib')
