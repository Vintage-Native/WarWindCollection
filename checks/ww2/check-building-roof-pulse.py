"""Capture original roof submissions across all 14 UI pulse phases.

0x477620 reads roofs-hidden byte 0x4c5fb0 independently of pulse 0x4dc8ec.
0x4786d6 submits frame damage_stage+2 at layer 5 (return 0x4786db).
The hook preserves the submitter and roof predicate, replacing only queue insertion.
Run this, then build and run --verify-diff for C++ and application-loop comparison.
"""
from pathlib import Path
import struct
import qemu_probe as q

q.put(0x47dab0, q.assemble('''cmpl $0x4786db,(%esp)
jne 1f
push %eax
mov 12(%esp),%eax
mov %eax,0x206000
pop %eax
1: ret'''))
q.put(0x47dc00, b'\xc3')
q.put(0x46bbf0, b'\xc3')
entity = 0x5c8d60 + 640 * 18
body = 'movl $14,0x743314\nmovl $18,0x743318\n'
expected = []
for hp in (650, 225):
    for hidden in (0, 1):
        for pulse in range(14):
            body += f'''movl ${hp},{entity+0xca}
movb ${hidden},0x4c5fb0
movb ${pulse},0x4dc8ec
movl $255,0x206000
pushl ${entity+0x52}
pushl $18
pushl ${entity}
pushl $3
movl $0x40d890,%eax
call *%eax
addl $16,%esp
movl 0x206000,%eax
outb %al,$0xe9
'''
            expected.append(255 if hidden else (4 if hp == 650 else 3))
result = q.run(body, setup=True, timeout=30)
assert result == bytes(expected), (list(result), expected)
Path(__file__).with_name('building-roof-pulse.bin').write_bytes(result)
print(f'Original executable: {len(result)} roof decisions verified across pulse, damage, and roof-toggle states')
