"""0x493210 real preview footprint, visibility, occupants and scenery."""
import itertools,json,struct
from pathlib import Path
import qemu_probe as q
def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
cases=[dict(type=t,hidden=h,category=c,scenery=s,hp=hp) for t,h,c,s,hp in itertools.product([0,2,19,30,31,39],[0,1],range(8),[0,252,370,-1],[0,100])]
body='mov $0x72b190,%edi\nmov $16384,%ecx\n1: movw $0,(%edi)\nmovl $370,2(%edi)\nadd $6,%edi\nloop 1b\n'
body+='mov $0x5ca160,%edi\nxor %eax,%eax\nmov $160,%ecx\nrep stosl\n' # entity 8
for c in cases:
 body+=f"mov $0x4df390,%edi\nmov ${0xffffffff if c['hidden'] else 0},%eax\nmov $128,%ecx\nrep stosl\n"
 body+=store(0x5ca160,c['type'])+store(0x5ca164,c['category'])+store(0x5ca22a,c['hp'])
 body+='movw $10,0x5ca1ae\nmovw $10,0x5ca1b0\n'
 body+=f"movw ${8 if c['category'] else 0},{0x72b190+6*1290}\n"
 body+=store(0x72b192+6*1290,c['scenery'])+store(0x72b192+6*1419,c['scenery'])
 body+=f"push $10\npush $10\npush ${c['type']}\npush $4\nmov $0x493210,%eax\ncall *%eax\nadd $16,%esp\noutb %al,$0xe9\n"
data=q.run(body,setup=False,timeout=60);assert len(data)==len(cases),(len(data),len(cases))
for c,result in zip(cases,data):c['result']=result
Path(__file__).with_name('movement').joinpath('original-construction-preview-site.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original construction preview site results')
