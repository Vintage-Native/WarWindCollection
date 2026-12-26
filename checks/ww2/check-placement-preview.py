"""Original preview branches 0x46e0d5..0x46e69d and real site helpers."""
import itertools,json,struct
from pathlib import Path
import qemu_probe as q
q.put(0x205000,q.assemble('sub $8,%esp\npush %ebx\npush %esi\npush %edi\npush %ebp\nmov 0x205100,%eax\nmov %eax,16(%esp)\nmov $0x46e0d5,%eax\njmp *%eax'))
def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def clear(a,n):return f'mov ${a},%edi\nxor %eax,%eax\nmov ${n},%ecx\nrep stosl\n'
cases=[]
for cursor,screen,camera,hidden in itertools.product([0,19,20,21,22,23,24,25,26,27,-1,0x12340014],[(8,25),(31,48),(32,49),(200,200),(487,455)],[(0,0),(50,50),(100,100)],[0,1]):
 cases.append(dict(cursor=cursor,screen=screen,camera=camera,hidden=hidden,type=0))
for t,screen,hidden in itertools.product(range(40),[(8,25),(200,200),(487,455)],[0,1]):
 cases.append(dict(cursor=20,screen=screen,camera=(100,100),hidden=hidden,type=t))
body='mov $0x72b190,%edi\nmov $16384,%ecx\n1: movw $0,(%edi)\nadd $6,%edi\nloop 1b\n'
body+=store(0x4c6178,4)+store(0x4c6158,1)
for c in cases:
 body+=store(0x205100,c['screen'][0] | c['screen'][1]<<16)+store(0x4c94b8,c['cursor'])
 body+=store(0x743314,c['camera'][0])+store(0x743318,c['camera'][1])+f"movb ${c['type']},0x708d60\n"
 body+=f"mov $0x4df390,%edi\nmov ${0xffffffff if c['hidden'] else 0},%eax\nmov $128,%ecx\nrep stosl\n"
 body+='mov $0x205000,%eax\ncall *%eax\nmov $0x5c6d00,%esi\nmov $16,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\nmovb 0x74338d,%al\noutb %al,$0xe9\n'
data=q.run(body,setup=False,timeout=60);assert len(data)==17*len(cases),(len(data),len(cases))
for i,c in enumerate(cases):c['rectangle']=list(struct.unpack_from('<4i',data,17*i));c['art']=data[17*i+16]
Path(__file__).with_name('movement').joinpath('original-placement-preview.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original placement previews')
