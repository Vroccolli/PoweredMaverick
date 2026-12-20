"""Prepare the pinned US PRX in the emitter's module-relative address space."""
import hashlib, struct, sys
from pathlib import Path
b = bytearray(Path(sys.argv[1]).read_bytes())
if hashlib.sha256(b).hexdigest() != 'b09b44b822b3159a3cfbe320e9556428f1e525b16497f6e7767b34e84134868a':
    raise SystemExit('Wrong ULUS10068 input')
segments = [struct.unpack_from('<8I', b, 52+i*32) for i in range(2)]
s = struct.unpack_from('<I', b, 32)[0]
count = 0
for _, kind, _, _, off, size in struct.iter_unpack('<6I16x', b[s:s+40*49]):
    if kind != 0x700000a0:
        continue
    pending = []
    for pos, info in struct.iter_unpack('<II', b[off:off+size]):
        count += 1
        target = segments[(info >> 8) & 255]
        base = segments[info >> 16][2]
        if pos+4 > target[4]: raise ValueError('relocation outside file-backed segment')
        p = target[1]+pos
        op = info & 255
        word = struct.unpack_from('<I', b, p)[0]
        if op == 2:
            struct.pack_into('<I', b, p, (word+base)&0xffffffff)
        elif op == 4 and base == 0:
            continue
        elif op == 5:
            pending.append((p,base))
        elif op == 6:
            lo = struct.unpack_from('<h', b, p)[0]
            for hi, addend in pending:
                if addend != base: raise ValueError('inconsistent HI16 pair')
                upper = struct.unpack_from('<H', b, hi)[0]
                struct.pack_into('<H', b, hi, (upper+((lo+base+32768)>>16))&65535)
            pending.clear()
            struct.pack_into('<H', b, p, (lo+base)&65535)
        else:
            raise ValueError(hex(info))
    if pending: raise ValueError('unpaired HI16')
if count != 50374: raise ValueError(count)
Path('relative.elf').write_bytes(b)
image = bytearray(segments[1][2]+segments[1][5])
for _, off, addr, _, size, _, _, _ in segments:
    image[addr:addr+size] = b[off:off+size]
Path('image.bin').write_bytes(image)
print(count, 'relocations processed, image size',len(image))
import csv
with open('../../maverick-hunter-x-study/index/main-functions.csv') as f:
    entries=sorted({int(row['address'],16)-0x8804000 for row in csv.DictReader(f)
                    if row['psp_import_stub']=='false'})
if len(entries)!=6427 or min(entries)<0 or max(entries)>=0x1a10b0:
    raise ValueError('catalogue mismatch')
ctors = list(struct.iter_unpack('<II', image[0x1cb398:0x1cbac8]))
if len(ctors)!=230 or any(priority or not 0<a<0x1a10b0 for a,priority in ctors):
    raise ValueError('constructor table')
entries=sorted(set(entries).union(a for a,_ in ctors))
# 13 stage resource lookup tables. Each entry is an adjustment and
# a function pointer. These methods are mostly called indirectly.
for off in range(0x1cbb50,0x1cbef0,8):
    adjust,target=struct.unpack_from('<II',image,off)
    if adjust or target%4 or target>=0x1a10b0:
        raise ValueError(f'Bad stage table entry at {off:x}')
    if target: entries.append(target)
entries=sorted(set(entries))
src=Path('toolkit/tools/allegrexrecomp/main.c').read_text(encoding='utf8')
for old,new in [('an->size = e->seg[0].filesz;', 'an->size = e->stub_addr + e->stub_size - an->base;'),
                ('int cap = 1 + 512 + nptr_avail;',f'int cap = 1 + 512 + nptr_avail + {len(entries)};'),
                ('seeds[nseeds++] = e->entry;', 'seeds[nseeds++] = e->entry;\nstatic const uint32_t known[] = {'+','.join(map(hex,entries))+'};\nfor(unsigned i=0;i<sizeof known/sizeof *known;i++) seeds[nseeds++]=known[i];')]:
    if src.count(old)!=1: raise ValueError(old)
    src=src.replace(old,new)
Path('main.c').write_text(src,encoding='utf8')
Path('image.rc').write_text('101 RCDATA "image.bin"\n')
print(len(entries),'seeds including constructors')

