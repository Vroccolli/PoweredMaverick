"""Isolated Windows replay of Vile's equipment menu and stage 6."""
from pathlib import Path
import struct, subprocess, concurrent.futures, os, sys
root=Path(__file__).resolve().parent
lab=root/'build/vile-test'
cases=[(0,9,0),(5,7,3),(13,0,5),(3,8,6),(4,10,10),(14,11,2),
       (9,4,11),(6,14,4),(2,12,8),(12,13,12),(7,2,1),(8,3,9),
       (10,6,13),(1,5,7),(11,1,14)]
costs=(root/'build/image.bin').read_bytes()[0x1aa0c3:0x1aa0f0]
for slot in zip(*cases):
    assert sorted(slot)==list(range(15))
def profile(loadout):
    data=bytearray((root/'build/nx/vile-source-SAVE.DAT').read_bytes())
    assert len(data)==36 and sum(costs[15*i+x] for i,x in enumerate(loadout))<=32
    data[0]=1
    data[12]=255
    data[16:19]=bytes(loadout)
    data[24:32]=struct.pack('<4H',32767,32767,32767,3)
    return data
route='370-375=8,540-545=4000,960-965=20,1020-1025=4000,1380-1383=4000'
actions='2385-2480=8000,2685-2780=1000,2985-3080=2000'
def measurements(d):
    data=(d/'state.bin').read_bytes()
    # One player snapshot per input poll. 0x32c is Vile's floating point energy.
    rec={struct.unpack_from('<I',data,j)[0]:j+4 for j in range(0,len(data),1028)}
    energy=lambda t: struct.unpack_from('<f',data,rec[t]+0x32c)[0]
    for t in (2385,2685,2985):
        e=energy(t-1)
        low=min(energy(j) for j in range(t,t+180))
        active=any(data[rec[j]+0xdb] for j in range(t,t+180))
        yield e,low,energy(min(t+295,3240)),active
names="""Cherry Blast|Necro Burst|Bumpty Boom
Humerus Crush|Rising Specter|Territorial Pow
Golden Right|Front Runner|Deadstar Hug
Distance Needler|Straight Nightmare|Peace Out Roller
Triple 7|Metal Crescent|Wild Horse Kick
Infinity Gig|Quick Homesick|Splash Hit
Serotinal Bullet|Longshot Gizmo|Dragon's Wrath
Popcorn Demon|Marooned Tomahawk|Bang Away Bomb
Buckshot Dance|Parasite Sword|Hot Icicle
Egoistic Pill|Two Headed Slash|Green-Eyed Lamp
Banzai Beetle|Fatboy|Rumbling Bang
Lost Lamb|Fire Murrain|Stubborn Crawler
Go-Getter Right|Nervous Ghost|Sea Dragon's Rage
Zip Zapper|Cerberus Phantom|Sword Bouquet
Spoiled Brat|Trident Line|Burning Drive""".splitlines()
def report():
    import csv
    rows=[]
    for i,loadout in enumerate(cases):
        d=lab/f'case{i:02}'
        log=(d/'trace.log').read_text(errors='replace')
        if not ('DBG 3240 scene 3 stage 6 char 1' in log and
                'Reached list 3240. Guest memory faults: 0' in log and
                (d/'ram2400.bin').read_bytes()[0x3837:0x383a]==bytes(loadout)):
            raise ValueError(f'Bad replay {i}')
        for j,(before,low,after,active) in enumerate(measurements(d)):
            good=active and before==after==32 and 0<=low<before
            rows.append([i,('Arm','Shoulder','Leg')[j],loadout[j],names[i].split('|')[j],
                         ('Y','X','A')[j],before,round(low,3),after,'PASS' if good else 'FAIL'])
    with (lab/'weapons.csv').open('w',newline='') as f:
        writer=csv.writer(f)
        writer.writerow(['Replay','Slot','Index','Weapon','Switch input','Start','Minimum','End','Activation'])
        writer.writerows(rows)
    print(sum(r[-1]=='PASS' for r in rows),'of 45 attacks passed')
    if any(r[-1]!='PASS' for r in rows): raise SystemExit(1)
def replay(i):
    d=lab/f'case{i:02}'
    d.mkdir(exist_ok=True)
    exe=d/'test.exe'
    src=lab/'test.exe'
    if not exe.exists(): os.link(src,exe)
    equip=cases[i]
    (d/'profile.bin').write_bytes(profile(equip))
    with (d/'trace.log').open('wb') as out:
        code=subprocess.run([str(exe),'--probe','3240',route+','+actions,'0','60'],cwd=d,stdout=out,stderr=subprocess.STDOUT,timeout=140).returncode
    log=(d/'trace.log').read_text(errors='replace')
    good=not code and 'DBG 3240 scene 3 stage 6 char 1' in log and 'Reached list 3240. Guest memory faults: 0' in log
    if good:
        ram=(d/'ram2400.bin').read_bytes()
        good=ram[0x3837:0x383a]==bytes(equip)
    print(i,equip,'PASS' if good else log[-240:],flush=True)
    return good
if __name__=='__main__':
    if sys.argv[1:]==["--report"]:
        report()
        sys.exit()
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        results=list(pool.map(replay,map(int,sys.argv[1:]) if sys.argv[1:] else range(len(cases))))
    if not all(results): sys.exit(1)
    if not sys.argv[1:]: report()
