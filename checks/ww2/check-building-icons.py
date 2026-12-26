"""Capture original 47b090, complete byte-sized domain and signed boundaries."""
import json,struct
from pathlib import Path
import qemu_probe as q
values=[-2147483648,-2147483647,-1,*range(256),2147483647]
body=''
for value in values:
 body+=f'push ${value}\nmov $0x47b090,%eax\ncall *%eax\nadd $4,%esp\nmov $4,%ecx\n1: outb %al,$0xe9\nshr $8,%eax\nloop 1b\n'
data=q.run(body,setup=False,timeout=20);assert len(data)==4*len(values)
refs=[dict(command=c,frame=f[0]) for c,f in zip(values,struct.iter_unpack('<i',data))]
Path(__file__).with_name('movement').joinpath('original-building-icons.json').write_text(json.dumps(refs,indent=2)+'\n')
print('Captured',len(refs),'building icon frames')
