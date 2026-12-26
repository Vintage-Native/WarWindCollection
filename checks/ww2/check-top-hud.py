"""B1: original 0x466460 ordered draw calls, clips, fonts and state mutations."""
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
cases=[];p=0x8ee0de+1762;e=0x5c8d60+4*640
for i in range(192):
 c=dict(faction=1+i%4,visible=[0,1,255][i//4%3],food=[0,1,-1][i//12%3],frame4=i//3%2,
        working=[0,1,-1][i//5%3],leader=0 if i%5==0 else 4,type=[0,1,18,32][i//7%4],
        name=i%3,storedType=18,gauge=[-2147483648,-1,0,4999,5000,5001,2147483647][i%7],
        hp=[0,1,20,500,-1][i//2%5],flags=[0,0xf0000000][i//4%2],
        gold=[0,-1,2147483647][i%3],foodValue=[0,5,-1][i//3%3],foodLimit=[0,5,10][i//9%3],
        resource=[0,10,-1][i//5%3],limit=[0,10,20][i//15%3],refresh=255)
 cases.append(c)
for start in range(0,len(cases),24):
 batch=cases[start:start+24];body=''
 for c in batch:
  for a,v in [(0x4b7a70,1),(0x4b3038,0),(0x4c5fa0,c['visible']),(0x4bbd7c,c['food']),
              (0x4c5f9c,c['frame4']),(0x8ee7b4,c['working']),(0x4c5e7c,c['refresh']),
              (0x210000,0x8001036c),(0x4dc490,8),(0x4dc494,487),(0x4dc498,25),(0x4dc49c,455),
              (p+0x2a,c['faction']),(p+0x37e,c['leader']),(p+0x2c6,c['storedType']),
              (p+0x326,c['gauge']),(p+0x32e,c['flags']),(p+0x2f2,c['gold']),
              (p+0x30a,c['foodValue']),(p+0x306,c['foodLimit']),(p+0x31e,c['resource']),(p+0x31a,c['limit']),
              (e,c['type']),(e+4,1),(e+0xca,c['hp']),(e+0x14e,0),(e+0x152,0x00434241 if c['name']==1 else 0),
              (0x5c8d60+0xca,0),(0x5c8d60+0x152,0x005a if c['name']==2 else 0),
              (p+0x2ca,0x00464544)]:body+=store(a,v)
  body+='mov $0x466460,%eax\ncall *%eax\nmov $0xee,%al\noutb %al,$0xe9\n'
  body+=dump(p+0x326,4)+dump(0x4c5e7c,4)
  for a in [0x4dc490,0x4dc498,0x4dc494,0x4dc49c]:body+=dump(a,4)
 data=q.run(body,setup=False,timeout=20);pos=0
 for c in batch:
  draws=[]
  while data[pos]!=0xee:
   kind=data[pos];pos+=1;n=[5,5,3,4][kind]
   values=list(struct.unpack_from('<'+'I'*n,data,pos));pos+=4*n
   clip=list(struct.unpack_from('<4i',data,pos));pos+=16;clip[2]+=1;clip[3]+=1
   font=struct.unpack_from('<I',data,pos)[0];pos+=4
   if kind in [0,1]:
    values=[v if k==0 and kind==0 or v<0x80000000 else v-0x100000000 for k,v in enumerate(values)]
   else:values.append(font)
   d=dict(kind=kind,values=values,clip=clip,text='')
   if kind==2:
    end=data.index(0,pos);d['text']=data[pos:end].decode();pos=end+1
   draws.append(d)
  pos+=1;c['draws']=draws
  c['after']=list(struct.unpack_from('<6i',data,pos));pos+=24
 assert pos==len(data),(pos,len(data))
Path(__file__).with_name('movement').joinpath('original-top-hud.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original top HUD draw sequences, clips, fonts and state changes')
