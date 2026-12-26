"""Execute 0x4732fc..0x47331a with every cursor byte and dword flag edges."""
import itertools,json,struct
from pathlib import Path
import qemu_probe as q
# Accepted clicks stop at the first instruction after the gate. Rejected clicks
# execute the original return; both paths restore the caller's actual frame.
q.put(0x47331b,q.assemble('xor %eax,%eax\npop %ebp\npop %edi\npop %esi\npop %ebx\nadd $44,%esp\nret'))
q.put(0x205000,q.assemble('sub $44,%esp\npush %ebx\npush %esi\npush %edi\npush %ebp\nmov $0x4732fc,%eax\njmp *%eax'))
cases=[dict(placement=p,art=a) for p,a in itertools.product([0,1,2,-1,-2147483648,2147483647],range(256))]
body=''
for c in cases:
 body+=f"movl ${c['placement'] & 0xffffffff},0x4c6158\nmovb ${c['art']},0x74338d\nmov $0x205000,%eax\ncall *%eax\noutb %al,$0xe9\n"
data=q.run(body,setup=False,timeout=30)
assert len(data)==len(cases)
for c,result in zip(cases,data):c['blocked']=bool(result)
Path(__file__).with_name('movement').joinpath('original-placement-click-gate.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original placement-click gate results')
