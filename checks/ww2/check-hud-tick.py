"""B1: execute original HUD tick through 0x46ab50, retaining real CRT rand.

Only presentation sinks are hooked. The function is stopped before the
separately scoped project/selection/notification refresh branches.
"""
import json, struct
from pathlib import Path
import qemu_probe as q

def store(a,v): return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n): return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
q.put(0x46ab50,q.assemble('pop %edi\npop %esi\npop %ebx\nadd $4,%esp\nret'))
q.put(0x46cf74,b'\xe9'+struct.pack('<i',0x46a9f0-0x46cf74-5))
q.put(0x44c460,b'\xc3')
q.put(0x466460,q.assemble('movb $1,0x210000\nret'))
q.put(0x466d20,b'\xc3')
q.put(0x44d3b0,q.assemble('pushal\nmovb $1,0x210004\nlea 36(%esp),%esi\nmov $0x210008,%edi\nmov $6,%ecx\nrep movsl\npopal\nret'))
cases=[]
# Include seeds producing the rare (<5 of 700) portrait branch.
seeds=[0,1,42,0xffffffff]+[s for s in range(4000) if (((s*214013+2531011)&0xffffffff)>>16&32767)%700<5]
for i in range(2400):
 c=dict(seed=seeds[i%len(seeds)],countdown=[-2147483648,-1,0,1,7,2147483647][i%6],
        mode=[0,5,6,7,8,10][i//6%6],gate=[0,1,65535][i//18%3],
        kill=[0,1,255][i//54%3],attack=[0,1,255][i//162%3],
        refresh=[0,1,2,4,7,255,0x80000000][i//3%7],
        top=[0,1,254,255][i//7%4],secondary=[0,1,254,255][i//11%4],
        selection=[0,1,254,255][i//13%4],visible=i%2,
        panel=[0,2,3,7][i//2%4],phase=i%256,reseed=i//29%2,
        clock=[0,1,0xffffffff][i//31%3],seedBase=[0,42,0xffffffff][i//37%3])
 cases.append(c)
for start in range(0,len(cases),100):
 batch=cases[start:start+100];body=''
 for c in batch:
  for a,key in [(0x4d0f58,'seed'),(0x4c6808,'countdown'),(0x4c6d3c,'mode'),(0x4c60f4,'gate'),
                (0x4c3990,'kill'),(0x4c398c,'attack'),(0x4c5e7c,'refresh'),(0x4c680c,'top'),
                (0x4c6810,'secondary'),(0x4c6814,'selection'),(0x4c5fa0,'visible'),
                (0x4c6168,'panel'),(0x4dc8ec,'phase')]: body+=store(a,c[key])
  for a,v in [(0x716070,506),(0x716074,121),(0x716078,528),(0x71607c,143),(0x210000,0),(0x210004,0)]: body+=store(a,v)
  body+=store(0x8ea6e0,c['clock'])+store(0x4c5e80,c['seedBase'])
  body+=f'mov ${0x46cf60 if c["reseed"] else 0x46a9f0},%eax\ncall *%eax\n'
  for a,n in [(0x4d0f58,4),(0x4c6808,4),(0x4c3990,1),(0x4c398c,1),(0x4c5e7c,4),
              (0x4c680c,1),(0x4c6810,1),(0x4c6814,1),(0x210000,1),(0x210004,28)]:body+=dump(a,n)
 data=q.run(body,setup=False,timeout=20);pos=0
 for c in batch:
  vals=struct.unpack_from('<IiBBIBBBB7i',data,pos);pos+=46
  c['result']=list(vals[:9]);c['border']=list(vals[10:]) if vals[9] else []
 assert pos==len(data),(pos,len(data))
Path(__file__).with_name('movement').joinpath('original-hud-tick.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original HUD tick states, RNG seeds and border requests')
