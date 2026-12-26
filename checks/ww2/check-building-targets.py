"""Original 0x4937d0 target eligibility and command rewriting, plus 0x487af0 posts."""
import json,struct,itertools
from pathlib import Path
import qemu_probe as q

def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
def faction(t):return 0 if t<=11 else 1 if t<=30 else 2 if t<=48 else 3 if t<=65 else 4 if t<=85 else {87:1,88:1,92:1,93:1,89:2,90:2,94:2,95:2,86:3,91:3}.get(t,0)
commands=[14,16,31,48,63,104,105,147]+list(range(148,163))
types=[0,11,12,14,16,18,24,25,30,31,33,35,48,49,52,54,62,65,66,70,72,85,86,87,89,91]
cases=[dict(command=c,type=t,scenario=s,mission=m) for c,t,s,m in itertools.product(commands,types,range(18),[0,2])]
# Eligibility is real; for dispatch only, nearest-building search is a recorded dependency
# already independently verified. Its four arguments and result are checked below.
q.put(0x492330,q.assemble('pushal\nmov $0xa2,%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $16,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nmov $6,%eax\nret'))
q.put(0x43c030,q.assemble('pushal\nmov $0xa1,%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $20,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
for start in range(0,len(cases),64):
 batch=cases[start:start+64];body=''
 for c in batch:
  s=c['scenario'];body+=store(0x4b7a70,2)+store(0x4c5e58,4)+store(0x4b3034,c['mission'])+store(0x4c2754,1)
  body+=store(0x8ee0de+1762+0x2a,2)+store(0x8ee0de+3524+0x2a,faction(c['type']))
  for i in range(12):
   body+=store(0x8ee0de+3524+0x332+4*i,(2 if i==6 else 0 if i==7 else 1) if s>=6 else 6)
   body+=store(0x5c8d60+640*5+0x102+4*i, (-1 if i!=s-6 else 0) if s>=6 else -1 if s==1 or s==3 and i!=7 else 7 if s==2 else 0)
  for e,values in [(4,{0:11,4:3,0x4a:2}),(5,{0:c['type'],4:1,0x4a:3 if s==4 else 2,0x14e:0xffffffff if s==5 else 0,0x4e:50|(60<<16)}),(6,{0:11,4:3,0x4a:2,0x4e:20|(30<<16)})]:
   for off,v in values.items():body+=store(0x5c8d60+640*e+off,v)
  body+=store(0x210000,c['command'])+store(0x5c44e4,c['command'])
  body+='push $5\npush $0x210000\npush $4\nmov $0x4937d0,%eax\ncall *%eax\nadd $12,%esp\nmov %eax,0x210004\n'+dump(0x210000,8)
  body+=f"push $5\npush ${c['command']}\npush $4\nmov $0x487af0,%eax\ncall *%eax\nadd $12,%esp\nmov $0xa3,%al\noutb %al,$0xe9\n"
 data=q.run(body,setup=False,timeout=20);pos=0
 for c in batch:
  c['values']=list(struct.unpack_from('<2i',data,pos));pos+=8;events=[]
  while data[pos]!=0xa3:
   tag=data[pos];n={0xa1:5,0xa2:4}[tag]
   events.append([tag,*struct.unpack_from('<'+'I'*n,data,pos+1)]);pos+=1+4*n
  pos+=1;c['events']=events
 assert pos==len(data)
Path(__file__).with_name('movement').joinpath('original-building-targets.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original building target gates and dispatches')
