"""Run a reproducible Normal difficulty input sequence and save fresh screenshots."""
import argparse
from pathlib import Path
import shutil
import subprocess
import time

root=Path(__file__).resolve().parent
build=root/'build'
route='370-375=8,505-508=10,540-545=4000,625-630=4000'

def replay(stage, end, buttons, interval=1, name=None):
    if not 0<=stage<=8 or not 1<=interval<=120 or end<700:
        raise ValueError('invalid stage, raster interval or run length')
    target=build/(name or f'stage-{stage}')
    if target.resolve().parent!=build.resolve():
        raise ValueError('use a single directory name')
    target.mkdir(exist_ok=True)
    pattern=route+(','+buttons if buttons else '')
    cmd=[str(build/'MaverickHunterX.exe'),'--probe',str(end),pattern,str(stage),str(interval)]
    manifest=target/'captures.txt'
    manifest.write_text('',encoding='utf-8')
    (target/'command.txt').write_text(subprocess.list2cmdline(cmd)+'\n',encoding='utf-8')
    started=time.time_ns()
    with (target/'trace.log').open('wb') as out:
        print(subprocess.list2cmdline(cmd),flush=True)
        result=subprocess.run(cmd,cwd=root,stdout=out,stderr=subprocess.STDOUT,timeout=max(120,end//10))
    log=(target/'trace.log').read_text(encoding='utf-8',errors='replace')
    fresh=[]
    for src in sorted(build.glob('frame-*.bmp')):
        if src.stat().st_mtime_ns>=started:
            shutil.copyfile(src,target/src.name)
            fresh.append(src.name)
    manifest.write_text('\n'.join(fresh)+'\n',encoding='utf-8')
    print(f'{len(fresh)} new captures in {target}')
    markers=['Stage entry 0, character 0',f'Reached list {end}. Guest memory faults: 0']
    if stage: markers.append(f'Stage diagnostic override {stage}')
    if result.returncode or any(m not in log for m in markers):
        raise SystemExit(f'Unexpected exit {result.returncode} or missing stage evidence\n{log[-1000:]}')
    print(log.splitlines()[-1])
    return log

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('stage',type=int,help='0 for the unmodified opening route, 1-8 diagnostic stage IDs')
    parser.add_argument('end',type=int,help='last display list')
    parser.add_argument('buttons',nargs='?',default='',help='additional Start-End=hex buttons separated by commas')
    parser.add_argument('--interval',type=int,default=1,help='render every Nth list (default all)')
    parser.add_argument('--name')
    args=parser.parse_args()
    replay(args.stage,args.end,args.buttons,args.interval,args.name)
