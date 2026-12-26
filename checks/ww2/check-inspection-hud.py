"""B3: original 469340 with a nonzero 0x5c6d14 inspection override.

Captures the ordered frame1 / mode7 frame40 / 466dd0 card draws, the 27
panel records 466dd0 and 468410 leave behind, and the refresh dword. The
selection is empty (head 0, count 0) and the mode is 0, 7 or 9, so this also
shows that the override precedes the selection and mode-9 dispatch.
"""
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
# kind 5 = 44be80, the opaque blit 468410 uses for some action icons.
hook(0x44be50,0,5);hook(0x44d100,1,5);hook(0x44c6d0,2,3,True);hook(0x44c710,3,4)
hook(0x44d3b0,4,6);hook(0x44be80,5,5)
# 448df0 has no loaded resources in the probe: serve known formats per ID so
# the singular/plural choice and signed %d substitution are observable.
formats={0x800007dd:b'T1',0x800007de:b'one',0x800007df:b'%d users',0x800007e0:b'T2',0x800007e1:b'single',0x800007e2:b'%d sup'}
stub='mov 4(%esp),%edx\nmov $0x207f00,%eax\n'
for k,(rid,text) in enumerate(formats.items()):
 q.put(0x207000+0x40*k,text+b'\0');stub+=f'cmp ${rid},%edx\njne 1f\nmov ${0x207000+0x40*k},%eax\n1:\n'
q.put(0x207f00,b'?\0');q.put(0x206c00,q.assemble(stub+'ret'));q.put(0x448df0,b'\xe9'+struct.pack('<i',0x206c00-0x448df0-5))
q.put(0x44c460,q.assemble('mov 4(%esp),%edx\nmov 0x210000,%eax\nmov %edx,0x210000\nret'))

p=0x8ee0de+1762
actions={0x2f2:100000,0x31e:100000,0x30a:100000,0x326:100000,0x32a:0x7ffffff,0x34a:2,0x34e:2}
actions.update({0x36+4*i:1 for i in range(40)})
cases=[]
values=[-1,0,1,2,-0x80000000]
i=0
for mode in [0,7,9]:
 for category,typ,owner in [(3,0,1),(3,10,1),(3,21,1),(3,31,1),(3,5,1),(3,0,2),(3,18,0),
                            (2,32,1),(1,18,1),(7,3,1),(0,0,0)]:
  for rules in [0,1]:
   c=dict(mode=mode,category=category,type=typ,owner=owner,rules=rules,
          faction=1+i%4,entity=[4,7,13][i%3],users=values[i%5],support=values[(i*3+1)%5],
          hp=[0,-5,1,40,100000][i%5],full=(i//2)%2,fields={})
   c['fields']={0x2a:c['faction'],0x2fe:c['users'],0x302:c['support']}
   if c['full']:c['fields'].update(actions)
   cases.append(c);i+=1
# Active owned non-HQ buildings with every action gate open (468410 icons,
# including the 44be80 opaque blits) in each mode and resource rule.
for mode in [0,7,9]:
 for rules in [0,1]:
  for typ in [5,1,2]:
   c=dict(mode=mode,category=3,type=typ,owner=1,rules=rules,faction=1+i%4,entity=[4,7,13][i%3],
          users=3,support=-7,hp=40,full=1,fields={})
   c['fields']={0x2a:c['faction'],0x2fe:3,0x302:-7};c['fields'].update(actions)
   cases.append(c);i+=1
for c in cases:
 e=0x5c8d60+640*c['entity']
 body='mov $0x8ee0de,%edi\nmov $3524,%ecx\nxor %eax,%eax\nrep stosb\nmov $0x4c5cf8,%edi\nmov $351,%ecx\nmov $0xa5,%al\nrep stosb\n'
 for entity in [0,c['entity']]:
  body+=f'mov ${0x5c8d60+entity*640},%edi\nxor %eax,%eax\nmov $160,%ecx\nrep stosl\n'
 for off,v in c['fields'].items():body+=store(p+off,v)
 for a,v in [(0x4b7a70,1),(0x4c5fcc,1),(0x4bbd7c,c['rules']),(0x4c6168,c['mode']),(0x4c6164,0),
             (0x4c5e58,0),(0x4c616c,0),(0x4b7df0,0),(0x5c6d14,c['entity']),(0x4c5e7c,255),
             (0x729178,0),(0x4dc8ec,0),
             (0x210000,0x8001036c),(0x4dc490,0),(0x4dc494,639),(0x4dc498,0),(0x4dc49c,479),
             (e,c['type']),(e+4,c['category']),(e+0x4a,c['owner']),(e+0x4e,50|(50<<16)),(e+0xca,c['hp'])]:
  body+=store(a,v)
 body+='mov $0x469340,%eax\ncall *%eax\nmov $0xee,%al\noutb %al,$0xe9\n'+dump(0x4c5e7c,4)+dump(0x4c5cf8,351)
 data=q.run(body,setup=False,timeout=20);pos=0;draws=[]
 while data[pos]!=0xee:
  kind=data[pos];pos+=1;n=[5,5,3,4,6,5][kind]
  vals=list(struct.unpack_from('<'+'I'*n,data,pos));pos+=4*n
  clip=list(struct.unpack_from('<4i',data,pos));pos+=16;clip[2]+=1;clip[3]+=1
  font=struct.unpack_from('<I',data,pos)[0];pos+=4
  if kind in [0,1,4,5]:vals=[v if k==0 and kind in [0,5] or v<0x80000000 else v-0x100000000 for k,v in enumerate(vals)]
  else:vals.append(font)
  d=dict(kind=kind,values=vals,clip=clip,text='')
  if kind==2:
   end=data.index(0,pos);d['text']=data[pos:end].decode('latin-1');pos=end+1
  draws.append(d)
 pos+=1;c['draws']=draws;c['refresh']=struct.unpack_from('<I',data,pos)[0];pos+=4
 c['slots']=[list(struct.unpack_from('<Biii',data,pos+13*k)) for k in range(27)];pos+=351
 assert pos==len(data),(pos,len(data))
 c['fields']={str(k):v for k,v in c['fields'].items()}
Path(__file__).with_name('movement').joinpath('original-inspection-hud.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original inspection-card sequences')
