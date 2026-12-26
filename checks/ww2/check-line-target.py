"""0x473527 line drag preparation, with original occupant lookup and axis stepper."""
import json,struct,itertools
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
q.put(0x40b420,q.assemble('pushal\nmov $0xa1,%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $16,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
q.put(0x473410,q.assemble('pop %ebp\npop %edi\npop %esi\npop %ebx\nadd $44,%esp\nret'))
q.put(0x205000,q.assemble('sub $44,%esp\npush %ebx\npush %esi\npush %edi\npush %ebp\nmov 64(%esp),%eax\nmov %eax,16(%esp)\nmovl $0x5c9760,40(%esp)\nmov $4,%esi\nmov $0x473527,%eax\njmp *%eax'))
refs=[]
lines=[(10,10,15,10),(15,10,10,10),(10,10,10,15),(10,15,10,10),(10,10,10,10),(10,10,15,15),(15,15,10,10)]
for mode,line,pattern,cam in itertools.product([0x56,0x57,0x58],lines,range(5),[0,2]):
 sx,sy,ex,ey=line;startcam=[1,1];camera=[cam,cam]
 start=[8+24*(sx-1),25+24*(sy-1)];end=[8+24*(ex-cam),25+24*(ey-cam)]
 occupied=[]
 if pattern in [1,2]:
  occupied=[(sx,sy)] if pattern==1 else [(x,y) for x in range(min(sx,ex),max(sx,ex)+1) for y in range(min(sy,ey),max(sy,ey)+1)]
 if pattern in [3,4]:occupied=[(ex,ey)]
 body='mov $0x72b190,%edi\nmov $98304,%ecx\nxor %eax,%eax\nrep stosb\n'
 body+=store(0x4c94b4,mode)+store(0x743314,cam)+store(0x743318,cam)+store(0x4c67d0,start[0]|(start[1]<<16))+store(0x4c67d4,1|(1<<16))
 body+=store(0x5c9760,12)+store(0x5c9760+4,1)+store(0x5c9760+0x4a,1)
 for e in [8]:
  b=0x5c8d60+640*e
  body+=f'mov ${b},%edi\nmov $640,%ecx\nxor %eax,%eax\nrep stosb\n'+store(b,12)+store(b+4,4 if pattern==3 else 5 if pattern==4 else 1)
  body+=store(b+0x4e,ex|(ey<<16))
 for x,y in occupied:body+=f'movw $8,{0x72b190+6*(128*y+x)}\n'
 body+=f'push ${end[0]|(end[1]<<16)}\nmov $0x205000,%eax\ncall *%eax\nadd $4,%esp\nmov $0xa2,%al\noutb %al,$0xe9\nmov $0x5c98e2,%esi\nmov $4,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
 data=q.run(body,setup=False,timeout=20);pos=0;calls=[]
 while data[pos]==0xa1:calls.append(list(struct.unpack_from('<4i',data,pos+1)));pos+=17
 assert data[pos]==0xa2 and len(data)==pos+5
 refs.append(dict(mode=mode,start=start,end=end,startcam=startcam,camera=camera,occupied=occupied,category=4 if pattern==3 else 5 if pattern==4 else 1,endpoint=[ex,ey],calls=calls,packed=struct.unpack_from('<i',data,pos+1)[0]))
Path(__file__).with_name('movement').joinpath('original-line-target.json').write_text(json.dumps(refs,separators=(',',':'))+'\n')
print('Captured',len(refs),'original wall/barrier line targets')
