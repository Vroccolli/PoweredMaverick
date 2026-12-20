"""Replay New Style dialogue through a private copy of the Windows live build."""
import argparse
import csv
import os
import subprocess
import sys
from pathlib import Path
here = Path(__file__).resolve().parent
sys.path.append(str(here.parents[2] / "PoweredUpNative"))
import native

local = native.local
fast = local / 'fast'
review = local / 'pc-intro-review'

def replace(src, key, value):
    if src.count(key) != 1:
        raise ValueError(f'Expected one hook for {key!r}')
    return src.replace(key, value)

def build():
    review.mkdir(exist_ok=True)
    # Release Start after narration. Leave the automatic street run unskipped.
    buttons = []
    for line in (native.here / 'intro.pad').read_text().splitlines():
        tick, key = [int(x, 0) for x in line.split()]
        if tick <= 3013:
            buttons.append('{%d,%d}' % (tick, key))
    assert buttons[-1] == '{3013,0}'
    (review / 'meter.hpp').write_text(r"""
#pragma once
#include <chrono>
#include <fstream>
namespace intro {
using Clock=std::chrono::steady_clock;
inline long long now(){return std::chrono::duration_cast<std::chrono::nanoseconds>(
    Clock::now().time_since_epoch()).count();}
struct Counters {long long plan{},copy{},draw{},mix{}; int jobs{},mixes{},shown{};};
inline Counters c;
struct Scope {
    long long& total;
    long long start=now();
    ~Scope(){total+=now()-start;}
};
}
""")
    view = (fast / 'pad_view.cpp').read_text()
    view = replace(view, '        MSG msg{};', '''
        static constexpr unsigned input[][2]={''' + ','.join(buttons) + r'''};
        static unsigned tick=0,index=0,mask=0;
        static std::ofstream timing("intro.csv");
        static long long previous=intro::now();
        if(!tick)timing<<"poll,wall_ns,view_ns,plan_ns,copy_ns,draw_ns,mix_ns,jobs,mixes,shown,width,capture_ns\n";
        ++tick;
        if(index<std::size(input) && tick==input[index][0])mask=input[index++][1];
        auto begin=intro::now();
        MSG msg{};''')
    view = replace(view, 'if(shown && pending_frame_)fps_.presented();',
                   'if(shown && pending_frame_){fps_.presented();++intro::c.shown;}')
    view = replace(view, '        return construction_ ? construction_input(state) : state;', r'''
        const auto end=intro::now();
        if(tick>=3000 && tick%120==0 && !scanout_.empty()){
            std::ofstream frame("intro-"+std::to_string(tick)+".rgba",std::ios::binary);
            for(int y=0;y<height;++y)
                frame.write(reinterpret_cast<const char*>(scanout_.data()+y*framebuffer.current().stride*4),width*4);
        }
        const auto &c=intro::c;
        timing<<tick<<','<<end-previous<<','<<end-begin<<','<<c.plan<<','<<c.copy<<','<<c.draw
              <<','<<c.mix<<','<<c.jobs<<','<<c.mixes<<','<<c.shown<<','<<dib_.bmiHeader.biWidth
              <<','<<intro::now()-end<<'\n';
        if(tick%120==0)timing.flush();
        intro::c={};
        previous=end;
        if(tick==4320)runtime.stop("user closed native game window");
        return PadState{mask};''')
    ge = (fast / 'mesh.cpp').read_text()
    ge = replace(ge, '    auto ranges=owned;', '    const auto entered=intro::now();\n    auto ranges=owned;')
    ge = replace(ge, '            if(!work.empty()){', '''            intro::c.plan+=intro::now()-entered;
            intro::c.jobs+=int(work.size());
            if(!work.empty()){
                auto mark=intro::now();''')
    ge = replace(ge, 'mesh::draw_list(work,transaction);', '''intro::c.copy+=intro::now()-mark;
                {intro::Scope t{intro::c.draw}; mesh::draw_list(work,transaction);}
                mark=intro::now();''')
    ge = replace(ge, 'transaction.commit(memory);', 'transaction.commit(memory);intro::c.copy+=intro::now()-mark;')
    mix = (fast / 'mix_me.cpp').read_text()
    mix = replace(mix, 'extra_samples)const{', 'extra_samples)const{\n intro::Scope t{intro::c.mix}; ++intro::c.mixes;')
    common = (fast / 'pad_view.rsp').read_text().split(' pad_view.cpp')[0]
    link = (local / 'extended-live.rsp').read_text()
    sources = []
    for name, src in [('pad_view',view),('mesh',ge),('mix_me',mix)]:
        key = 'intro_' + name
        # Preserve relative includes of the generated Windows translation units.
        (fast / (key+'.cpp')).write_text('#include "../pc-intro-review/meter.hpp"\n'+src)
        sources.append(key+'.cpp')
        link = replace(link,'fast/'+name+'.obj','fast/'+key+'.obj')
        if name == 'pad_view':
            (review/'reference.rsp').write_text(replace(link,'ExtendedLive.exe','IntroReference.exe'))
    (review/'profile.rsp').write_text(replace(link,'ExtendedLive.exe','IntroProfile.exe'))
    (review/'compile.rsp').write_text(common+' /MP3 '+' '.join(sources))
    cmd = (native.here/'window-route.cmd').read_text().split('cl @window_route.rsp')[0]
    cmd = cmd.replace('%~dp0local\\fast',str(fast))
    cmd += 'cl @../pc-intro-review/compile.rsp || exit /b 1\ncd ..\n'
    cmd += 'link @pc-intro-review/reference.rsp || exit /b 1\nlink @pc-intro-review/profile.rsp || exit /b 1\n'
    (review/'build.cmd').write_text(cmd)
    subprocess.run(['cmd.exe','/d','/c',str(review/'build.cmd')],cwd=native.here,check=True)

def summarize():
    """Keep the conversation and the intervening camera pan separate."""
    windows = [('Roll',3360,3600), ('Pan',3600,3720), ('Wily',3720,4320),
               ('Full sequence',3360,4320)]
    with (review/'summary.csv').open('w',newline='') as output:
        writer = csv.writer(output)
        writer.writerow(['run','scene','first','last','width','presented','fps','mean_ms',
                         'p95_ms','over_25ms','plan_ms','copy_ms','draw_ms','mix_ms','view_ms',
                         'capture_ms','jobs_per_frame'])
        for path in sorted(review.glob('run-*/intro.csv')):
            with path.open() as source:
                rows = list(csv.DictReader(source))
            if len(rows)!=4320 or any(None in r.values() for r in rows):
                print('Incomplete replay',path.parent.name)
                continue
            for name,start,end in windows:
                part=rows[start:end]
                assert all(int(r['poll'])==i for i,r in enumerate(part,start+1))
                n=len(part)
                def total(column):
                    return sum(int(r[column]) for r in part)
                times=sorted(int(r['wall_ns']) for r in part)
                width,={int(r['width']) for r in part}
                presented=total('shown')
                profile=total('jobs')>0
                def mean(key):
                    if not profile and key in ('plan','copy','draw','mix'):
                        return ''
                    return round(total(key+'_ns')/n/1e6,3)
                writer.writerow([path.parent.name,name,start+1,end,width,presented,
                                 round(presented*1e9/sum(times),2),mean('wall'),
                                 round(times[(95*n+99)//100-1]/1e6,3),sum(t>25000000 for t in times),
                                 *map(mean,['plan','copy','draw','mix','view','capture']),
                                 round(total('jobs')/n,1) if profile else ''])
    print((review/'summary.csv').read_text())

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build', action='store_true')
    parser.add_argument('--summary', action='store_true')
    parser.add_argument('--reference', action='store_true', help='keep original graphics and mixer objects')
    parser.add_argument('--scale', type=int, choices=range(1,5),default=1)
    args = parser.parse_args()
    if args.summary:
        summarize()
    elif args.build:
        build()
    else:
        os.environ['POWEREDUP_RENDER_SCALE']=str(args.scale)
        native.executables['extended-window']='IntroReference' if args.reference else 'IntroProfile'
        sys.argv=[sys.argv[0],'--extended-window']
        sys.exit(native.launch(run_root=review))
