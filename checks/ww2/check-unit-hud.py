"""B2: original 0x466dd0 unit/vehicle cards, with real stat and skill helpers."""
import json, struct
from pathlib import Path
import qemu_probe as q
def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
def hook(addr,kind,n,string=False):
 code=f'pushal\nmov ${kind},%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov ${n*4},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
 for a in [0x4dc490,0x4dc498,0x4dc494,0x4dc49c,0x210000]:code+=dump(a,4)
 if string:
  code+='mov 48(%esp),%esi\n2: lodsb\noutb %al,$0xe9\ntest %al,%al\njnz 2b\n'
 code+='popal\nret'
 target=0x205000+kind*0x400
 q.put(target,q.assemble(code));q.put(addr,b'\xe9'+struct.pack('<i',target-addr-5))
hook(0x44be50,0,5);hook(0x44d100,1,5);hook(0x44c6d0,2,3,True);hook(0x44c710,3,4)
hook(0x44d3b0,4,6)
q.put(0x44c460,q.assemble('mov 4(%esp),%edx\nmov 0x210000,%eax\nmov %edx,0x210000\nret'))

cases=[];p=0x8ee0de+1762;e=0x5c8d60+4*640
for i in range(192):
 c=dict(faction=1+i%4,category=1+i//4%2,type=[0,18,32,53,64,65][i//8%6],
        owner=[0,1,2,5][i//3%4],food=i%2,page=i//2%2,phase=i%14,
        flags=[0,1,2,4,8,16,24,0x200000,0x400000,0x3fe00000][i//2%10],
        hp=[0,1,50,500][i%4],mana=[0,1,500][i%3],magic=i%5,
        name=i%2,cargo=i%4,equipment=[0,0x400,0x800,0xfff][i//7%4],
        skill=i%4,residue=0x12345678,skills=([0]*12 if i%3==0 else [(-1 if k in [0,1,6,7,8,10,11] else i%6) for k in range(12)]))
 cases.append(c)
for c in cases:
 body=''
 for a in list(range(0x743300,0x743310,4))+list(range(0x5c6d20,0x5c6d50,4)):body+=store(a,19)
 # Zero complete records, including item-zero sentinel, for reproducibility.
 for entity in [0,4,8,9,10,11]:
  body+=f'mov ${0x5c8d60+entity*640},%edi\nxor %eax,%eax\nmov $160,%ecx\nrep stosl\n'
 for a,v in [(0x4b7a70,1),(0x4c5e58,4),(0x4bbd7c,c['food']),(0x729178,c['page']),
             (0x4dc8ec,c['phase']),(0x210000,0x8001036c),(0x4dc490,488),(0x4dc494,639),(0x4dc498,90),(0x4dc49c,324),
             (p+0x2a,c['faction']),(p+0x32e,0),(e,c['type']),(e+4,c['category']),
             (e+0x4a,c['owner']),(e+0xca,c['hp']),(e+0xe6,c['mana']),(e+0x11e,c['magic']),
             (e+0x14e,c['flags']),(e+0x152,0x00434241 if c['name'] else 0),
             (e+0x11a,c['skill']),(e+0x116,c['skill']),(e+0x112,c['skill'])]:body+=store(a,v)
 for k,v in enumerate(c['skills']):body+=store(e+0x102+4*k,v)
 body+=f"movw ${c['equipment']},{e+0x48}\n"
 for k in range(4):
  item=0x5c8d60+(8+k)*640
  for a,v in [(item,8+k),(item+0x56,0x2000000 if k%2 else 0),(item+0x52,0x800102b4),(item+8,k),
              (e+0xba+4*k,8+k if k<c['cargo'] else 0)]:body+=store(a,v)
 # Original unit path reads uninitialized caller stack when food is disabled
 # and consumption <=0. Seed it explicitly; do not silently call it zero.
 body+=f"movl ${c['residue']},-44(%esp)\npush $4\npush ${e}\nmov $0x466dd0,%eax\ncall *%eax\nadd $8,%esp\nmov $0xee,%al\noutb %al,$0xe9\n"
 body+=dump(0x743300,16)+dump(0x5c6d20,48)
 data=q.run(body,setup=False,timeout=20);pos=0;draws=[]
 while data[pos]!=0xee:
  kind=data[pos];pos+=1;n=[5,5,3,4,6][kind]
  values=list(struct.unpack_from('<'+'I'*n,data,pos));pos+=4*n
  clip=list(struct.unpack_from('<4i',data,pos));pos+=16;clip[2]+=1;clip[3]+=1
  font=struct.unpack_from('<I',data,pos)[0];pos+=4
  if kind in [0,1,4]:values=[v if k==0 and kind==0 or v<0x80000000 else v-0x100000000 for k,v in enumerate(values)]
  else:values.append(font)
  d=dict(kind=kind,values=values,clip=clip,text='')
  if kind==2:
   end=data.index(0,pos);d['text']=data[pos:end].decode();pos=end+1
  draws.append(d)
 pos+=1;c['draws']=draws;c['after']=list(struct.unpack_from('<16i',data,pos));pos+=64
 assert pos==len(data),(pos,len(data))
Path(__file__).with_name('movement').joinpath('original-unit-hud.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original unit/vehicle card sequences and state')
