"""Run with the isolated I replay output and five 0.3.7 reference captures."""
import csv
from pathlib import Path
import sys

root=Path(sys.argv[1])
log=(root/'boot.log').read_text()
if 'MHX Switch 0.4.4' not in log or 'Exit after 1898 presents, guest faults 0' not in log:
    raise SystemExit('Incomplete introduction replay')
with (root/'timing.csv').open() as f:
    rows={int(r['frame']):r for r in csv.DictReader(f)}

def image(path):
    data=bytearray(path.read_bytes())
    if len(data)!=54+1280*720*4:
        raise SystemExit(f'Bad capture size for {path}')
    for y in range(14,48):
        start=54+4*(1280*y+1116)
        data[start:start+148*4]=bytes(148*4)
    return data

for frame,mode in [(1100,1),(1260,2),(1400,2),(1550,2),(1850,0)]:
    sample=rows[frame-2]
    if int(sample['select_fast'])!=mode or (mode and not int(sample['cache_hits'])):
        raise SystemExit(f'Unexpected shader or cache at {frame}')
    if mode==2 and not int(sample['fx_triangles']):
        raise SystemExit(f'No specialised intro effects at {frame}')
    if frame in (1400,1550) and not int(sample['transparent_skipped']):
        raise SystemExit(f'Invisible triangles reached the GPU at {frame}')
    if mode!=2 and (int(sample['transparent_skipped']) or int(sample['fx_triangles'])):
        raise SystemExit(f'Intro optimisation outside reveal at {frame}')
    if image(root/f'hd-{frame}.bmp')!=image(Path(__file__).parent/f'build/nx/intro037-{frame}.bmp'):
        raise SystemExit(f'Image changed at {frame}')
print('Boss select, introduction and stage entry matched outside FPS overlay')
