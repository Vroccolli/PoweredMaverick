"""Check the dedicated L replay, using a local stage-select payload in slot 1."""
from pathlib import Path
import csv, sys

def require(success, message):
    if not success:
        raise SystemExit(message)

root=Path(sys.argv[1])
log=(root/'boot.log').read_text()
for expected in ('MHX Switch 0.4.4','SD slot roundtrip and overwrite guard passed',
                 'Read MMMHX0000 cap 36 len 0 result 00000000',
                 'Write MMMHX0001 cap 36 len 36 result 00000000',
                 'Exit after 1798 presents, guest faults 0'):
    require(expected in log,expected+' missing')
files=[root/'test-save'/f'ULUS10068MMMHX{i:04d}'/'SAVE.DAT' for i in (0,1)]
source=files[0].read_bytes()
require(len(source)==36 and any(source) and files[1].read_bytes()==source,'stage save mismatch')
for frame in (605,630,1100,1450,1480,1740):
    bmp=root/f'hd-{frame:04d}.bmp'
    require(bmp.stat().st_size==54+1280*720*4,'missing menu capture')
    if frame in (605,630,1480):
        data=bmp.read_bytes()
        for row in range(8):
            pos=54+4*(500+1280*(155+56*row))
            expected='5ce4ff' if row==int(frame==1480) else '602913' if frame==605 and row==7 else '86401d'
            require(data[pos:pos+3].hex()==expected,f'bad selection or row count on {frame}')
print('Continue and stage-select save matched all 36 bytes')

with (root/'timing.csv').open() as f:
    menu=next(row for row in csv.DictReader(f) if row['frame']=='1098')
require(menu['select_fast']=='1' and int(menu['cache_hits'])>=51 and
        menu['decoded_pixels']=='0','stage-select texture reuse failed')

# Read the centres of the 4x4 pixel blocks, including the selected row's dark ink.
def glyphs(data,x,y,count,selected):
    ink=bytes.fromhex('391607' if selected else 'fffaf3')
    def lit(x,y):
        start=54+4*(1280*y+x)
        return data[start:start+3]==ink
    return [tuple(sum(16>>i for i in range(5) if lit(x+24*n+4*i+1,y+4*j+1))
                  for j in range(7)) for n in range(count)]

font=dict(X=(17,17,10,4,10,17,17),V=(17,17,17,17,17,10,4),
          I=(31,4,4,4,4,4,31),L=(16,16,16,16,16,16,31),E=(31,16,16,30,16,16,31),
          H=(17,17,17,31,17,17,17),A=(14,17,17,31,17,17,17),
          R=(30,17,17,30,20,18,17),D=(30,17,17,17,17,17,30),
          N=(17,25,25,21,19,19,17),O=(14,17,17,17,17,17,14),M=(17,27,21,21,17,17,17))
for frame,selected in ((630,0),(1480,1)):
    data=(root/f'hd-{frame:04d}.bmp').read_bytes()
    for row in (0,2):
        save=root/'test-save'/f'ULUS10068MMMHX{row:04d}'/'SAVE.DAT'
        if not save.exists(): continue
        actor,difficulty=save.read_bytes()[:2]
        for x,label in [(548,('X','VILE')[actor]),(840,('NORMAL','HARD')[difficulty])]:
            require(glyphs(data,x,154+row*56,len(label),row==selected)==[font[c] for c in label],
                    f'Wrong label at frame {frame}, slot {row+1}, expected {label}')
print('Character and difficulty labels matched test profiles')
