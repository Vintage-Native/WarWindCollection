"""Original 0x4740c0 anchor writes, with modal/panel UI sinks intercepted."""
import itertools,json,struct
from pathlib import Path
import qemu_probe as q
for a in [0x499310,0x471570]: q.put(a,b'\xc3')
def store(a,v): return f'movl ${v & 0xffffffff},{a}\n'
xs=[-32768,-1,0,487,488,489,500,628,629,65544]
ys=[-1,25,325,453,454]
cases=[dict(x=x,y=y,cursor=c,hud=h,modal=m,camera=cam)
       for x,y,c,h,m,cam in itertools.product(xs,ys,[0,24,25,0x12340019,-1],[0,1],[0,1,2],[(50,-60),(0x7fffffff,-2147483648)])]
for start in range(0,len(cases),128):
    batch=cases[start:start+128];body=''
    for c in batch:
        for a,v in [(0x4c5e64,int(c['modal']==1)),(0x4c5e68,int(c['modal']==2)),
                    (0x4c94b8,c['cursor']),(0x4c5fa0,c['hud']),
                    (0x743314,c['camera'][0]),(0x743318,c['camera'][1]),
                    (0x4c67d0,0x12345678),(0x4c67d4,0x12345678)]: body+=store(a,v)
        p=(c['x']&65535)|((c['y']&65535)<<16)
        body+=f'push ${p}\nmov $0x4740c0,%eax\ncall *%eax\nadd $4,%esp\nmov $0x4c67d0,%esi\nmov $8,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
    data=q.run(body,setup=False,timeout=20);assert len(data)==8*len(batch)
    for i,c in enumerate(batch): c['anchor']=list(struct.unpack_from('<4h',data,8*i))
Path(__file__).with_name('movement').joinpath('original-wall-line-anchor.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original wall-line anchor states')
