"""Capture the original construction click tail for adjacent-memory slots 27/28.

These are raw handler observations, not proof of reachability with modal globals set.
Do not initialize these addresses as independent submenu records: they alias globals.
"""
import itertools
import json
import struct
import sys
from pathlib import Path
import qemu_probe as q

def store(address, value):
    return f'movl ${value & 0xffffffff},{address}\n'

def dump(address, size):
    return f'mov ${address},%esi\nmov ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'

# Only the notice sinks are intercepted. The selection-cleanup callees are real.
q.put(0x448df0, bytes.fromhex('8b442404c3'))
q.put(0x46acc0, q.assemble('ret'))
cases = []
full = '--full-input' in sys.argv
for slot, mission in itertools.product([27, 28], [0, 1, 15, 16, 128, 255, -1]):
    column, row = slot - 24, 6
    q.put(0x205000, q.assemble(
        f'sub $16,%esp\npush %ebx\npush %esi\npush %edi\npush %ebp\n'
        f'movl ${column},28(%esp)\nmov ${row},%esi\n'
        f'mov ${slot},%eax\nmov ${slot*3},%ecx\nmov ${slot*13},%edi\n'
        'mov $0x472189,%edx\njmp *%edx'))
    body = ''
    # The PE's initial bytes here are zero; selection and mission state overlap them.
    for a in range(0x4c5e54, 0x4c5e74, 4):
        body += store(a, 0)
    body += store(0x4c5e58, 4) + store(0x4c5e6c, mission)
    body += store(0x4b7a70, 1) + store(0x4c5e7c, 0) + store(0x4c94d8, 7)
    body += store(0x4c6168, 3) + store(0x4c5fa0, 1) + store(0x5c6d14, 0)
    body += store(0x4c94b8, 0) + store(0x4c5ff0, 0x123456a5)
    for a in [0x716070, 0x716074, 0x716078, 0x71607c]:
        body += store(a, 0x12345678)
    for entity, next_id in [(4, 5), (5, 0)]:
        base = 0x5c8d60 + 640 * entity
        body += store(base+0x86, next_id) + store(base+0x56, 4) + store(base+0x4a, 1)
    body += dump(0x4c5cf8+slot*13, 13)
    if full:
        point = (505+30*column) | ((96+32*row) << 16)
        body += f'push ${point}\nmov $0x4740c0,%eax\ncall *%eax\nadd $4,%esp\n'
        for a in [0x5c8d60+640*4+0x56, 0x4c94d8, 0x4c5ff0]:
            body += dump(a, 4)
        body += f'push ${point}\npush $0\nmov $0x472e60,%eax\ncall *%eax\nadd $8,%esp\n'
        body += dump(0x4c5ff0, 4)
    else:
        body += 'mov $0x205000,%eax\ncall *%eax\n'
    for a, size in [(0x5c8d60+640*4+0x56, 4), (0x5c8d60+640*5+0x56, 4),
                    (0x4c5e7c, 4), (0x4c94d8, 4), (0x716070, 16)]:
        body += dump(a, size)
    data = q.run(body, setup=False, timeout=20)
    assert len(data) == (61 if full else 45), (slot, mission, data.hex())
    cases.append(dict(slot=slot, column=column, row=row, mission=mission,
                      record=list(struct.unpack_from('<Biii', data)),
                      values=list(struct.unpack_from('<8I', data, 29 if full else 13))))
    if full:
        cases[-1]['afterDown'] = list(struct.unpack_from('<3I', data, 13))
        cases[-1]['readyAfterUp'] = struct.unpack_from('<I', data, 25)[0]
out = Path(__file__).with_name('movement') / ('original-submenu-aliases-full.json' if full else 'original-submenu-aliases.json')
out.write_text(json.dumps(cases, separators=(',', ':'))+'\n')
print('Captured', len(cases), 'adjacent-memory construction click cases')
