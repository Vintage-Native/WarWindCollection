"""Audit original 0x456130 decisions; no game strings or assets are exported.

Stubs supply cursor/faction, record resource requests, and return empty strings.
The results in tooltip-audit.txt cover the original behavior. C++ parity needs a separate check.
"""
from pathlib import Path
import json
import struct
import qemu_probe as q

q.put(0x44c240, q.assemble('mov 4(%esp),%eax\nmov 0x206000,%edx\nmov %edx,(%eax)\nret'))
q.put(0x465460, q.assemble('mov $1,%eax\nret'))
q.put(0x4940a0, q.assemble('mov 4(%esp),%eax\nmov %eax,0x206004\nret'))
q.put(0x494060, q.assemble('movl $1,0x206010\nret'))
q.put(0x448df0, q.assemble('mov 4(%esp),%eax\nmov 0x206014,%edx\nmov %eax,0x206008(%edx)\naddl $4,0x206014\nmov $0x206018,%eax\nret'))
q.put(0x206018, b'\0')
cases = []
def add(name, panel, x, y, expected, extra=''):
    cases.append((name, panel, x, y, expected, extra))
R = 0x80000000
for slot in range(3):
    for occupied in (False, True):
        add(f'inventory_{slot}_{occupied}', 0, 508+45*slot, 254,
            [R+(0xda+7 if occupied else 0x3c3),0,0,0],
            f'movl ${2 if occupied else 0},{0x5c8d60+640+0xba+slot*4}\n')
for kind in (0,5,9):
    for level in range(7):
        for col in range(6):
            valid = col < level or (kind not in (5,9) and col == 0)
            suffix = (0x700+col if kind == 5 else 0x6fb+col if kind == 9 else 0x6f4 if level == 0 else 0x6f5+col)
            add(f'skill_{kind}_{level}_{col}', 0, 511+17*col, 223,
                [0,R+0x6e8+kind,R+suffix,1] if valid else [0,0,0,0],
                f'movb $1,0x729178\nmovl ${kind},0x5c6d20\nmovl ${level},0x5c6d24\n')
for owner in (1,2):
    for x,y,rid in ((605,121,0x6e5),(605,144,0x6e6),(605,167,0x6e7),(609,302,0x6e0),(552,196,0x6dd)):
        add(f'vehicle_{owner}_{rid:x}',1,x,y,[R+rid if owner==1 else 0,0,0,0],
            f'movl ${owner},{0x5c8d60+640+0x4a}\n')
for index in (0,1,7,20):
    add(f'ability_{index}',3,505,96,[R+0xc+index,0,0,0],
        f'movb $5,0x4c5cf8\nmovl ${index},0x4c5cf9\n')
# Original's second-column horizontal hover limit is 564, although its
# nominal 28-pixel icon ends at 562. This is an observed original oddity.
add('construction_column1_gap',3,563,96,[R+5,0,0,0],
    'movb $2,0x4c5d05\nmovl $2,0x4c5d06\n')
body = ''
for name,panel,x,y,expected,extra in cases:
    body += f'''movl ${panel},0x4c6168
movl $1,0x4c6178
movl $1,0x4c5e58
movl $1,0x4b7a70
movl $0,{0x5c8d60+640}
movl $7,{0x5c8d60+1280}
movl $1,{0x5c8d60+640+0x4a}
movl $1,{0x5c8d60+640+0x11e}
movl $3,0x4bc53c
movb $0,0x729178
movl ${x+(y<<16)},0x206000
movl $0,0x4c6124
movl $0,0x206004
movl $0,0x206008
movl $0,0x20600c
movl $0,0x206010
movl $0,0x206014
{extra}
mov $0x456130,%eax
call *%eax
mov $0x206004,%esi
mov $16,%ecx
1: lodsb
outb %al,$0xe9
loop 1b
'''
raw = q.run(body, setup=False, timeout=30)
assert len(raw) == len(cases)*16, (len(raw),len(cases))
report = []
for i,(name,panel,x,y,expected,extra) in enumerate(cases):
    got = list(struct.unpack_from('<4I',raw,i*16))
    assert got == expected, (name,got,expected)
    report.append(dict(case=name,panel=panel,x=x,y=y,resource=hex(got[0]),
                       text_resources=[hex(v) for v in got[1:3] if v],raw_text=bool(got[3])))
Path(__file__).with_name('tooltip-audit.json').write_text(json.dumps(report,indent=2)+'\n')
print(f'Original tooltip audit: {len(cases)} decisions verified; C++ parity NOT asserted')
