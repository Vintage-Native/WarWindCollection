"""B3: original 469340 mode9 ordered project draws."""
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
q.put(0x44c460,q.assemble('mov 4(%esp),%edx\nmov 0x210000,%eax\nmov %edx,0x210000\nret'))

cases=[];p=0x8ee0de+1762
for faction in range(1,5):
 for page in range(3):
  for count in [0,5,6,7,18]:
   c=dict(faction=faction,page=page,count=count,rows=[])
   body=''
   for a,v in [(0x4b7a70,1),(p+0x2a,faction),(0x4c6168,9),(0x4c6164,page),(0x4c616c,count),
               (0x5c6d14,0),(0x4c5e7c,255),(0x4b7df0,count),(0x716088,0),
               (0x210000,0x8001036c),(0x4dc490,0),(0x4dc494,639),(0x4dc498,0),(0x4dc49c,479)]:body+=store(a,v)
   for i in range(count):
    e=40+i;b=0x5c8d60+640*e;row=0x716098+24*i
    kind=[9,10,11,12,28,29,30,31,32][i%9]
    owner=2 if i%8==7 else 1;timer=0 if i%7==6 else i*3+1;copy=50
    c['rows'].append([e,kind,timer,copy,owner,i%4])
    for a,v in [(row,e),(row+8,timer),(row+12,copy),(row+16,kind),
                (b,18),(b+4,1),(b+0x4a,owner),(b+0xb6,0),(b+0x1e4,3),(b+0x13a,0x50),
                (b+0x152,0x00434241 if i%4 else 0)]:body+=store(a,v)
   body+='mov $0x469340,%eax\ncall *%eax\nmov $0xee,%al\noutb %al,$0xe9\n'+dump(0x4c5e7c,4)
   data=q.run(body,setup=False,timeout=20);pos=0;draws=[]
   while data[pos]!=0xee:
    kind=data[pos];pos+=1;n=[5,5,3,4][kind]
    values=list(struct.unpack_from('<'+'I'*n,data,pos));pos+=4*n
    clip=list(struct.unpack_from('<4i',data,pos));pos+=16;clip[2]+=1;clip[3]+=1
    font=struct.unpack_from('<I',data,pos)[0];pos+=4
    if kind in [0,1]:values=[v if k==0 and kind==0 or v<0x80000000 else v-0x100000000 for k,v in enumerate(values)]
    else:values.append(font)
    d=dict(kind=kind,values=values,clip=clip,text='')
    if kind==2:
     end=data.index(0,pos);d['text']=data[pos:end].decode();pos=end+1
    draws.append(d)
   pos+=1;c['draws']=draws;c['refresh']=struct.unpack_from('<I',data,pos)[0];pos+=4
   assert pos==len(data)
   cases.append(c)
Path(__file__).with_name('movement').joinpath('original-projects-hud.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original project panel draw sequences')
