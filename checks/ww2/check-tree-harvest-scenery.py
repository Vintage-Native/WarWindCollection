"""Bounded original gathering branch 0x429c24..0x429c73 (inside0x429780).
Verify local and nonlocal replacement IDs; not full pickup or rendering parity.
"""
import struct
import qemu_probe as q
q.put(0x429c73, b'\xc3')
body = ''; expected = []
for owner in (1,2):
    for sid in range(9):
        for x in (20,21,22):
            y=30
            body += f'''movl $1,0x4b7a70
movl ${owner},{0x5c8d60+640+0x4a}
movl ${sid},{0x72b192+6*(128*y+x)}
mov $640,%esi
mov ${x},%ebp
sub $32,%esp
movl ${y},20(%esp)
mov $0x429c24,%eax
call *%eax
mov 16(%esp),%eax
add $32,%esp
mov %eax,0x206000
mov $0x206000,%esi
mov $4,%ecx
1: lodsb
outb %al,$0xe9
loop 1b
'''
            expected.append(25+(x+y)%3 if owner==1 else sid+1000)
raw=q.run(body,setup=False,timeout=15)
assert raw==struct.pack('<'+'I'*len(expected),*expected)
print(f'Original harvest scenery: {len(expected)} local/nonlocal replacement decisions verified')
