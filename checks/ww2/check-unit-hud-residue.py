"""Verify live 469340 callers' otherwise-uninitialized unit supply stack slot."""
import struct
import qemu_probe as q
q.put(0x44bc00,b'\xc3') # retain actual 44be50 wrapper and its argument pushes
q.put(0x466dd0,q.assemble('mov -32(%esp),%eax\nmov $4,%ecx\n1: outb %al,$0xe9\nshr $8,%eax\nloop 1b\nret'))
for portrait in [0,4]:
 for mode in [0,1,2]:
  body=f'movl $0x12345678,-100(%esp)\nmovl $1,0x4c6178\nmovl $1,0x4b7a70\nmovl ${mode},0x4c6168\nmovl ${portrait},0x5c6d14\nmovl $4,0x4c5e58\nmovl $1,0x5c6d10\nmovl $0,{0x5c8d60+4*640+0x86}\nmov $0x469340,%eax\ncall *%eax\n'
  data=q.run(body,setup=False,timeout=20)
  assert data==bytes(4),(portrait,mode,data.hex())
print('Verified zero supply residue through both live card callers, 6 cases')
