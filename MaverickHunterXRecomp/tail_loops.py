"""Turn cycles of direct guest tail branches into stack-local dispatch loops."""
from pathlib import Path
import re

body = re.compile(r'static void psp_body_([0-9A-F]{8})\(uint32_t _entry\) {')
wrapper = re.compile(r'void psp_(\w+)\(void\) { psp_body_(\w+)\(0x(\w+)u\); }')
tail = re.compile(r'psp_((?:func|at)_\w+)\(\);(?= return;|\n})')

def lower_loops():
    paths = sorted(Path('generated').glob('mhx_funcs_*.c'))
    aliases, edges, files = {}, {}, {}
    for path in paths:
        s = path.read_text()
        for name, owner, addr in wrapper.findall(s):
            aliases[name] = (owner, addr)
        parts = body.split(s)
        for owner, part in zip(parts[1::2], parts[2::2]):
            files[owner] = path
            edges[owner] = set(tail.findall(part))
    # Tarjan's algorithm. Only tail transfers internal to a cycle need rewriting.
    index, low, stack, active, groups = {}, {}, [], set(), {}
    def visit(a):
        index[a] = low[a] = len(index)
        stack.append(a)
        active.add(a)
        for b in sorted(graph[a]):
            if b not in index:
                visit(b)
                low[a] = min(low[a], low[b])
            elif b in active:
                low[a] = min(low[a], index[b])
        if low[a] == index[a]:
            group = []
            while True:
                b = stack.pop()
                active.remove(b)
                group.append(b)
                if b == a:
                    break
            if len(group)>1 or a in graph[a]:
                for b in group:
                    groups[b] = a
    graph = {a:{aliases[n][0] for n in names if n in aliases} for a,names in edges.items()}
    for a in graph:
        if a not in index:
            visit(a)
    if '00121848' not in groups:
        raise ValueError('display worker loop missing')
    drivers, labels = {}, {}
    for owner, addr in sorted(set(aliases.values())):
        labels.setdefault(owner, []).append(addr)
    for key in sorted(set(groups.values())):
        code = []
        cases = []
        for a in sorted(b for b in groups if groups[b]==key):
            code.append(f'void psp_body_{a}(uint32_t, uint32_t *);')
            cases.extend(f'case 0x{addr}u:' for addr in labels[a])
            cases.append(f'    psp_body_{a}(pc, &next); break;')
        drivers[key] = '\n'.join(code+[f'void mhx_loop_{key}(uint32_t pc) {{',
            '  for (;;) { uint32_t next=0xffffffffu; switch(pc) {', *cases,
            '    default: return;', '  } if(next==0xffffffffu) return; pc=next; }','}'])
    changed = []
    for path in sorted({files[a] for a in groups}):
        parts = body.split(path.read_text())
        out = [parts[0]]
        for a, part in zip(parts[1::2], parts[2::2]):
            if a not in groups:
                out += [f'static void psp_body_{a}(uint32_t _entry) {{',part]
                continue
            key = groups[a]
            def branch(m):
                owner, addr = aliases.get(m[1],(None,None))
                return f'*mhx_next=0x{addr}u;' if groups.get(owner)==key else m[0]
            part = tail.sub(branch,part)
            part = wrapper.sub(lambda m:f'void psp_{m[1]}(void) {{ mhx_loop_{key}(0x{m[3]}u); }}',part)
            out += [f'void mhx_loop_{key}(uint32_t);\n',
                    f'void psp_body_{a}(uint32_t _entry, uint32_t *mhx_next) {{',part]
        out.extend('\n'+src+'\n' for k,src in drivers.items() if files[k]==path)
        path.write_text(''.join(out))
        changed.append(path.as_posix())
    Path('loops.rsp').write_text(' '.join(changed))
    print(len(drivers),'tail loops in',len(changed),'units')

if __name__=='__main__':
    lower_loops()
