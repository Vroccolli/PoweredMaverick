"""Audit generated address annotations separately from execution checks."""
from pathlib import Path
import re, json, hashlib
root=Path(__file__).parent/'build'
gen=root/'generated'
addresses=set()
traps=set()
entries=set()
for f in gen.glob('mhx_funcs_*.c'):
    s=f.read_text()
    addresses.update(int(a,16) for a in re.findall(r'/\* ([0-9A-F]{8})  ',s))
    traps.update(re.findall(r'psp_unimplemented\(0x([0-9A-F]{8})',s))
    entries.update(int(a,16) for a in re.findall(r'void psp_func_([0-9A-F]{8})\(void\) \{',s))
seeds=set(map(lambda x:int(x,16),re.search(r'known\[\] = \{([^}]+)',(root/'main.c').read_text())[1].split(',')))
import csv
with open(root.parent.parent/'maverick-hunter-x-study/index/main-functions.csv') as f:
    catalog={int(r['address'],16)-0x8804000 for r in csv.DictReader(f) if r['psp_import_stub']=='false'}
imports=set(int(a,16) for a in re.findall(r'void psp_import_([0-9A-F]{8})',(gen/'mhx_imports.c').read_text()))
text=set(range(0,0x1a10b0,4))
result=dict(generated_game_entries=len(entries&text),stub_wrappers=len(entries-text),additional_seeds=len(seeds-catalog),catalogue_entries=len(catalog),missing_catalogue_entries=sorted(map(hex,catalog-entries)),text_words=len(text),annotated_text_words=len(text&addresses),outside_text=len(addresses-text),unsupported_sites=sorted(traps),unreferenced_imports=sorted(map(hex,set(range(0x1a10b0,0x1a1650,8))-imports)),import_thunks=len(imports))
for name in ['relative.elf','image.bin','MaverickHunterX.exe']:
    result[name]=hashlib.sha256((root/name).read_bytes()).hexdigest()
(root/'audit.json').write_text(json.dumps(result,indent=2))
print({k:len(v) if isinstance(v,list) else v for k,v in result.items()})

