"""0x473841..0x47388b: placement reset and cursor-word retention."""
import itertools,json,struct
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
# Return at the common continuation, with the enclosing routine's stack restored.
q.put(0x473e06,q.assemble('pop %ebp\npop %edi\npop %esi\npop %ebx\nadd $44,%esp\nret'))
q.put(0x205000,q.assemble('sub $44,%esp\npush %ebx\npush %esi\npush %edi\npush %ebp\nmov $0x473841,%eax\njmp *%eax'))
for a in [0x44c3d0,0x44c430]:q.put(a,b'\xc3')
cases=[dict(cursor=c,placement=p,line=l) for c,p,l in itertools.product([0,14,15,16,25,0x1234000f,0x12340019,-1],[-1,0,1,2],[-1,0,1,2])]
body=''
for c in cases:
 body+=store(0x4c94b4,0x12345678)+store(0x4c94b8,c['cursor'])+store(0x4c6158,c['placement'])+store(0x4c615c,c['line'])
 body+='mov $0x205000,%eax\ncall *%eax\n'
 for a,n in [(0x4c94b4,8),(0x4c6158,8)]:body+=f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
data=q.run(body,setup=False,timeout=20);assert len(data)==16*len(cases)
for i,c in enumerate(cases):c['result']=list(struct.unpack_from('<4i',data,16*i))
Path(__file__).with_name('movement').joinpath('original-target-completion.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original target completion states')
