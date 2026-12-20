"""Flame Mammoth diagnostic entry, then controller input only."""
import argparse
import hashlib
import subprocess
from replay import build, replay, root, route

def press(frames, duration, mask):
    return ','.join(f'{f}-{f+duration-1}={mask:x}' for f in frames)

approach = ','.join([
    '1470-3631=20,2200-2490=8000,2500-2590=8000,2600-2690=8000,2700-2790=8000',
    press([1630,1688,1746,1854,1891,1970,2060,2121,2160,2338,2373,
           2573,2607,2680,2818,2856,2920,3010,3100,3190,3608],22,0x4000),
    '3652-3980=80',
    press(range(3654,3865,21),18,0x4000)
])
dialogue = approach + ',4020-5050=80,' + press(range(4050,4731,40),7,0x4000)
stage_select = dialogue + (
    ',5070-5073=20,5078-7450=20,5091-5110=2000,5118-5137=1000,'
    '6060-6081=4000,6770-6791=4000,7030-7051=4000,7270-7291=4000'
)
penguin = stage_select + ',7980-7984=80,8040-8046=4000,8190-8196=4000'
snow = ','.join([
    penguin, '8730-13480=20,8880-8905=2000,8960-8985=1000,9060-9080=4000,9200-9220=4000',
    press(range(8880,10326,85),71,0x8000),
    press(range(9460,9799,26),18,0x4000),
    press(range(10410,11601,85),71,0x8000),
    press(range(10105,12090,64),22,0x4000),
    press(range(12113,12741,19),13,0x4000),
    '13050-13067=4000,13760-13920=80,13820-13840=4000,13950-14110=20'
])

def verify_captures():
    folder = build/'boots'
    fresh = (folder/'captures.txt').read_text().splitlines()
    # Inspected Normal route with raster interval 30, including the BMP headers.
    for frame, expected in {
        3900:'1f238a9730d8e8dc2f2d3827196a1fcb77e47074eadade9a323f40e5856232a4',
        4680:'ee2d2b0995ecc5efa713a85e919c0a3547d36d47bdd9dc9751fd075f436282c0',
        4860:'76e7f4953ed9250db517bdb99ae0be0a4ed353c6ba51702dcb131f89c22f54f6',
        8040:'eed45bc84869a456de6c9369b5a8df7d2dd1ff02f666f0994a02101392e1fea4',
        9420:'a0f2366702d52329c0580a93d48fcab019902bc6c71f6640527f5336fb7f630d',
        12120:'d3ddce91bb571800af59b06cec0220e8a88918e4b10a03d9fa65fc1777634d14',
        12660:'8f17b81cd6e23f5f95a27d6ecd5a06b1e318ffda75aa3e48978716ac5059b2d1',
        13260:'036ce8b950a931b596e0fb9bc4b28db513f5bb5c88608e3ca6c7172397728f2f',
        13500:'339092566128a86758e50202c08ba189340709f08a9609937bdbc8f193b23026',
        13800:'5416334298fcf89f2be91ce2a032863014e1126f0abe4eb2509c95a273f614c3',
        13830:'7bc2f27d376d2cd367d54388b445d393142ed35e1975a9aa07d8b6ad83ff7273',
        14040:'ddec720db35f8a228e27a7b917250c38dec3a30bbf7987f4b05470be6b753653',
        14400:'79dd3fb2a65275f986c0703c09fc3db14143dc28df7d9953ca0db5e4a18eeafe',
    }.items():
        path = folder/f'frame-{frame}.bmp'
        if path.name not in fresh or hashlib.sha256(path.read_bytes()).hexdigest()!=expected:
            raise SystemExit(f'Review missing or changed frame {frame}')
    print('Both capsule sequences, stage selection and post-upgrade movement matched.')

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--play', action='store_true', help='Hand control to the keyboard at Chill Penguin')
    parser.add_argument('--interval', type=int, default=30, help='Headless raster interval')
    options = parser.parse_args()
    if options.play:
        with (build/'capsule-preview.log').open('wb') as out:
            subprocess.run([build/'MaverickHunterX.exe','--preview','0',route+','+penguin,'7'],
                           cwd=root, stdout=out, stderr=subprocess.STDOUT, check=True)
    else:
        log = replay(7,14400,snow,options.interval,'boots')
        if log.count('Stage diagnostic override') != 1 or 'Stage 1 part 0 view -' not in log:
            raise SystemExit('Missing game-driven transition to Chill Penguin')
        if options.interval == 30:
            verify_captures()
