"""Verify the private SD layout and optionally compare an MHX Switch self-test."""
import argparse
import hashlib
from pathlib import Path
import re
import struct

root=Path(__file__).resolve().parent
app=root/'build/nx/sd/switch/MaverickHunterX'
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('results', nargs='?',type=Path,help='folder containing boot.log and self-test BMPs')
args=parser.parse_args()

def check(ok,why):
    if not ok: raise SystemExit(why)

data=(app/'MaverickHunterX.nro').read_bytes()
asset=struct.unpack_from('<I',data,24)[0]
check(data[16:20]==b'NRO0' and data[asset:asset+4]==b'ASET','invalid Switch application')
nacp,size,rom,length=struct.unpack_from('<QQQQ',data,asset+24)
meta=data[asset+nacp:asset+nacp+size]
check(meta.startswith(b'Maverick Hunter X - Native') and b'0.4.4' in meta,'wrong NACP')
for stage in ('vert','frag','select','intro','rays','glow'):
    shader=(root/f'build/nx/mhx.{stage}.dksh').read_bytes()
    check(shader.startswith(b'DKSH') and shader in data,'missing deko3d '+stage)
check(asset+rom+length==len(data),'RomFS size mismatch')
image=(root/'build/image.bin').read_bytes()
check(hashlib.sha256(image).hexdigest()=='87184667564725fac94113f8b70c9460ccf528258c163d08d78658d9827bffbf'
      and image in data[asset+rom:],'missing or changed US module')
check(b'sdmc:/switch/MaverickHunterX/MaverickHunterX.iso' in data and b'PoweredUpData' not in data,'wrong SD paths')
check(not (app/'selftest.txt').exists(),'interactive package has testing enabled')
with (app/'MaverickHunterX.iso').open('rb') as f:
    check(hashlib.file_digest(f,'sha256').hexdigest()=='da9d4b1a4af58a8e7b4fab325dcc95c44df7e2124f9b1edbf4284491bc69db27','wrong ISO')
print('Package verified',hashlib.sha256(data).hexdigest())
if args.results:
    log=(args.results/'boot.log').read_text()
    for marker in ('MHX Switch 0.4.4','Handoff passed, 230 constructors','Disc SHA-256 verified',
                   'deko3d 1280x720, 1270x720 viewport','Display ready, self-test 1'):
        check(marker in log,marker+' missing')
    check("SD slot roundtrip and overwrite guard passed" in log,"missing SD save test")
    check("Write MMMHXSYS cap 52 len 52 result 00000000" in log or
          "Read MMMHXSYS cap 52 len 0 result 00000000" in log,"system data failure")
    check("Save cancellation self-test passed" in log,"missing save cancellation test")
    check("Audio started 1" in log and re.search(r"Audio queued [1-9]\d+ dropped 0 audible [1-9]\d+",log),
          "no non-silent audio submitted")
    check(re.search(r"ATRAC blocks [1-9]\d+ audible [1-9]\d+ errors 0",log),"ATRAC decode failure")
    from array import array
    import sys
    pcm=array('h')
    pcm.frombytes((args.results/'test.pcm').read_bytes())
    if sys.byteorder!='little': pcm.byteswap()
    check(len(pcm)==2048*int(re.findall(r'Audio queued (\d+)',log)[-1]),'incomplete audio capture')
    for ch in range(2):
        music=pcm[2*48000*2+ch:2*48000*9:2]
        clipped=music.count(32767)+music.count(-32768)
        dc=sum(music)/len(music)
        print('Channel',ch,'range',min(music),max(music),'clipped',clipped,'DC',round(dc,2))
        check(min(music)<-1000 and max(music)>1000 and abs(dc)<250 and clipped<len(music)//1000,
              'distorted title audio')
    voices=re.findall(r"Voice decoded (\d+)/(\d+) samples",log)
    print("Voice samples",voices)
    check(len(voices)>=3 and all(a==b for a,b in voices[:3]),"incomplete opening voices")
    scenes=set()
    for frame in (420,600,990,1350,1510,1740,1920):
        name=f'frame-{frame:04d}.bmp'
        ref=root/'build/stage-0'/name
        actual=args.results/f'hd-{frame:04d}.bmp'
        pixels=actual.read_bytes()
        check(len(pixels)==54+1280*720*4 and pixels[:2]==b'BM' and
              struct.unpack_from('<ii',pixels,18)==(1280,-720),'invalid HD frame')
        check(re.search(rf'list {frame}, [1-9]\d* triangles, [1-9]\d* runs',log),'missing draw log')
        overlay=b''.join(pixels[54+4*(y*1280+1116):54+4*(y*1280+1264)] for y in range(14,48))
        check(overlay.count(bytes.fromhex('abe968ff'))>=400 and
              overlay.count(bytes.fromhex('ffffffff'))>=200,'FPS label or digits missing')
        check(re.search(rf'list {frame}, .*? [1-9]\d*\.\d FPS',log),'missing FPS sample')
        if frame>600:
            # The silent desktop route has already skipped dialogue by this point.
            body=pixels[54+1280*4*60::16]
            check(len(set(body))>60,"empty highway capture")
            scenes.add(hashlib.sha256(body).digest())
            continue
        reference=ref.read_bytes()
        # Compare at original pixel centers. HD edges may cover different samples.
        error=samples=0
        for y in range(272):
            row=1280*int((y+.5)*720/272)
            for x in range(480):
                if 14<=row//1280<48 and 1116<=5+int((x+.5)*1270/480)<1264:
                    continue
                samples+=1
                a=54+4*(480*y+x)
                b=54+4*(row+5+int((x+.5)*1270/480))
                error+=sum(abs(reference[a+i]-pixels[b+i]) for i in range(3))
        mae=error/(samples*3)
        print(actual.name,'mean absolute channel difference',round(mae,4))
        check(mae<(0.5 if frame<=600 else 4),f'Review changed HD rendering at {frame}')
    check(len(scenes)==5,'unchanged stage captures')
    match=re.search(r'List 1920 stage 0 camera (-?\d+) faults 0',log)
    check(match and int(match[1]) < -100,'highway movement not confirmed')
    check(re.search(r'Exit after \d+ presents, guest faults 0',log),'missing clean exit')
    def pause_crop(frame):
        pixels=(args.results/f'hd-{frame}.bmp').read_bytes()
        check(len(pixels)==54+1280*720*4,'missing pause capture')
        return b''.join(pixels[54+4*(y*1280+820):54+4*(y*1280+1040)] for y in range(150,185))
    label=pause_crop(2040)
    check(hashlib.sha256(label).hexdigest()=="cde7936c1f3072af7bc080c6c0fe71b65a6cb7ae61ce23f2311b1ba9af76298a","X Buster menu missing")
    check(label==pause_crop(2160) and label!=pause_crop(2520),'pause/resume overlay')
    camera={int(f):int(x) for f,x in re.findall(r'List (\d+) stage 0 camera (-?\d+) faults 0',log)}
    check(camera[2040]==camera[2160] and camera[2520]<camera[2160]-100,'pause/resume camera')
    check('Exit after 2518 presents, guest faults 0' in log,'pause test incomplete')
    import csv
    with (args.results/'timing.csv').open() as stream:
        samples=list(csv.DictReader(stream))
    check([int(t['frame']) for t in samples]==list(range(1,2519)),'missing timing rows')
    check(all(int(t['guest_vblanks'])==1 for t in samples[1:]),'unexpected VBlank count')
    ready=samples[1508-1]  # GE list 1510
    check(int(ready['transparent_skipped'])>=2 and int(ready['fx_triangles'])>0,
          'READY overlay optimisation inactive')
    banner=(args.results/'hd-1510.bmp').read_bytes()[54+1280*4*240:54+1280*4*510]
    check(hashlib.sha256(banner).hexdigest()=='5fc807fb46bcbd2bb35591b825889890f0004f6984cde86c3dbe256ba8551812',
          'READY banner changed from the 0.4.1 reference')
    print('READY banner matched and invisible draws skipped')
    print('Start opened the pause screen and resumed movement')
    print('Highway movement and zero faults confirmed')
