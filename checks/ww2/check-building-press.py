"""Original 0x471570 building-panel press draws, intercepting only sprite sinks."""
import json, struct
from pathlib import Path
import qemu_probe as q

def store(a, v): return f'movl ${v & 0xffffffff},{a}\n'
for address, tag in [(0x44be50, 0xa1), (0x44be80, 0xa2)]:
    q.put(address, q.assemble(f'pushal\nmov ${tag},%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $20,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
points = [(x,y) for x in range(503,655) for y in range(119,318)]
points += [(-32768,0),(32767,32767),(65536+505,65536+121)]
cases = [dict(x=x,y=y,faction=1,kind=4,frameBias=0) for x,y in points]
cases += [dict(x=x,y=y,faction=f,kind=k,frameBias=b)
          for f in range(1,5) for k in [0,6,255] for b in [-56,0,0x7fffffff]
          for x,y in [(505,121),(549,121),(549,189),(549,190),(593,121),(637,289)]]
for start in range(0,len(cases),128):
    batch=cases[start:start+128];body=''
    for c in batch:
        body += store(0x4c6168,2)+store(0x4b7a70,1)+store(0x8ee0de+1762+0x2a,c['faction'])
        for slot in range(27):
            a=0x4c5cf8+13*slot
            body += f"movb ${c['kind']},{a}\n"+store(a+9,c['frameBias']+slot)
        body += 'movb $0,0x4c5e57\n'
        p=(c['x']&65535)|((c['y']&65535)<<16)
        body += f'push $0\npush ${p}\nmov $0x471570,%eax\ncall *%eax\nadd $8,%esp\nmov $0xa3,%al\noutb %al,$0xe9\n'
    data=q.run(body,setup=False,timeout=20);pos=0
    for c in batch:
        c['draws']=[]
        while data[pos]!=0xa3:
            tag=data[pos];assert tag in [0xa1,0xa2]
            c['draws'].append([tag,*struct.unpack_from('<5I',data,pos+1)]);pos+=21
        pos+=1
    assert pos==len(data)
Path(__file__).with_name('movement').joinpath('original-building-press.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original building-panel press draw sequences')
