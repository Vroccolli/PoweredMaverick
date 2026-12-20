from vile_tests import *
import csv
folder=lab/'combat'
def trial(name,inputs,gear=(0,0,0),path=route,end=3240,passive=0,interval=120,clears=255,probe="test.exe"):
    d=folder/name
    d.mkdir(exist_ok=True,parents=True)
    exe=d/probe
    if not exe.exists(): os.link(lab/probe,exe)
    b=profile(gear)
    b[8]=passive
    b[12]=clears
    (d/'profile.bin').write_bytes(b)
    with (d/'trace.log').open('wb') as out:
        ret=subprocess.run([str(exe),'--probe',str(end),path+','+inputs,'0',str(interval)],cwd=d,stdout=out,stderr=subprocess.STDOUT,timeout=160)
    log=(d/'trace.log').read_text(errors='replace')
    if ret.returncode or f'Reached list {end}. Guest memory faults: 0' not in log or f'DBG {end} scene 3' not in log:
        print(name,log[-200:],flush=True)
        return False
    print(name,'complete',flush=True)
    return True
def states(name):
    t=(folder/name/'state.bin').read_bytes()
    return {struct.unpack_from('<I',t,i)[0]:t[i+4:i+1028] for i in range(0,len(t),1028)}
def air(i):
    jumps=','.join(f'{t-15}-{t+8}=4000' for t in (2385,2685,2985))
    return trial(f'air{i:02}',jumps+','+actions,cases[i])
def compare(mode):
    return trial(f'mask{mode}','2660-3239=20',path=route.split('1380')[0].replace('965=20','965=80')+'1620-1623=4000',clears=mode)
def damage(k):
    inputs='2660-3239=20'+['',',2940-3239=8000',',2940-3239=1000',',2940-3239=2000'][k]
    return trial(f'damage{k}',inputs,path=route.split('1380')[0].replace('965=20','965=80')+'1620-1623=4000',interval=120,probe="combat.exe")
def roller(index):
    return trial(f'roll{index}', '2660-3239=20,2995-3005=2000,3065-3075=2000,3135-3145=2000',(0,0,index),path=route.split('1380')[0].replace('965=20','965=80')+'1620-1623=4000',interval=120,probe='combat.exe')
def confirm(i):
    jumps=','.join(f'{t-15}-{t+8}=4000' for t in (2385,2685))
    return trial(f'confirm{i}',jumps+','+actions,cases[i],interval=90,end=2760)
def value(x,k):
    return struct.unpack_from('<f',x,k)[0]
def report_air():
    rows=[]
    for i,gear in enumerate(cases):
        x=states(f'air{i:02}')
        log=(folder/f'air{i:02}/trace.log').read_text(errors='replace')
        assert 'Reached list 3240. Guest memory faults: 0' in log
        for slot,t in enumerate((2385,2685,2985)):
            assert x[t][858:861]==bytes(gear)
            floor=value(x[t-16],48)
            airborne=[j for j in range(t,t+50) if value(x[j],48)>floor+1]
            # Shoulder shots can clear byte 219 before discharge. Require both a change
            # from the jump animation and actual energy expenditure above the floor.
            firing=[j for j in airborne if x[j][220]!=x[t][220] and value(x[j],812)<value(x[t],812)==32]
            rows.append([i,names[i].split('|')[slot],('Y','X','A')[slot],round(value(x[t],48)-floor,2),
                         firing[0] if firing else '',round(min(value(x[j],812) for j in airborne),2) if airborne else '',
                         value(x[min(t+250,3240)],812),'PASS' if firing and value(x[min(t+250,3240)],812)==32 else 'CHECK'])
    with (folder/'air.csv').open('w',newline='') as out:
        w=csv.writer(out)
        w.writerow(['Case','Weapon','Button','Height above start','First active list','Minimum energy in air','Recovered energy','Result'])
        w.writerows(rows)
    print(sum(r[-1]=='PASS' for r in rows),'of 45 airborne attacks passed')
    for row in rows:
        if row[-1]!='PASS': print(row)
def report_passives():
    with (folder/'passives.csv').open('w',newline='') as out:
        w=csv.writer(out)
        w.writerow(['Boss mask','Active flags','Speed per frame','First hit list','HP lost'])
        for mask in (111,127,239,255):
            d=f'mask{mask}'
            x=states(d)
            flags=(folder/d/'ram3240.bin').read_bytes()[0x3836]
            speed=(value(x[2760],44)-value(x[2700],44))/60
            hit=next(i for i in range(2661,3241) if x[i][862]<x[i-1][862])
            loss=x[hit-1][862]-x[hit][862]
            assert flags==((mask&128)>>5 | (mask&16)>>3)
            assert abs(speed-(1.7 if flags&2 else 1.2))<.01 and loss==(3 if flags&4 else 6)
            w.writerow([hex(mask),flags,round(speed,2),hit,loss])
    print('Passive comparisons passed')
def jump_bomb(t):
    return trial(f'jumpbomb{t}',f'2660-3239=20,{t-15}-{t+2}=4000,{t}-{t+10}=2000',path=route.split('1380')[0].replace('965=20','965=80')+'1620-1623=4000',interval=120,probe='combat.exe')
def report_damage():
    import re
    with (folder/'damage.csv').open('w',newline='') as out:
        w=csv.writer(out)
        w.writerow(['Replay','Weapon','List','Object','Type','HP before','HP after'])
        for d,weapon in [('damage0','Control'),('damage1','Cherry Blast'),('damage2','Front Runner'),
                         ('damage3','Bumpty Boom'),('jumpbomb3040','Bumpty Boom'),('roll3','Territorial Pow'),
                         ('roll6','Peace Out Roller'),('roll10','Wild Horse Kick')]:
            log=(folder/d/'trace.log').read_text(errors='replace')
            assert 'Reached list 3240. Guest memory faults: 0' in log
            # Exclude projectile HP consumption, retain the three observed enemy types.
            hits=re.findall(r'^HP (\d+) unit 22 obj (\w+) type (001c8328|001c8350|001c86e0) xy .*? hp (\d+) to (\d+)',log,re.M)
            if not hits: w.writerow([d,weapon,'No hit','','','',''])
            for hit in hits: w.writerow([d,weapon,*hit])
            print(weapon,len(hits),'enemy HP decreases')
if __name__=='__main__':
    if '--run' in sys.argv:
        with concurrent.futures.ThreadPoolExecutor(4) as pool:
            for fn,ids in [(air,range(15)),(compare,[111,127,239,255]),(confirm,[2,4,5,14]),
                           (damage,range(4)),(roller,[3,6,10]),(jump_bomb,[3040])]:
                if not all(list(pool.map(fn,ids))):sys.exit(1)
    report_air()
    report_passives()
    report_damage()
