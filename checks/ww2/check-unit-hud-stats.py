"""B2 original stat helpers: DWORD overflow, float spills and item/owner modifiers."""
import json,struct
from pathlib import Path
import qemu_probe as q
def store(a,v):return f'movl ${v&0xffffffff},{a}\n'
cases=[];e=0x5c8d60+4*640;d=0x4bc4d0+184*18
values=[-2147483648,-1,0,1,5,2147483646,2147483647]
for i in range(168):
 c=dict(value=values[i%7],flags=[0,1,4,0x1000000,0x400000,0x10000000][i//7%6],
        equipment=[0,4,0x400,0xc08][i//3%4],bonus=[0,0x20000000,0x40000000,0x80000000][i//5%4],
        cargo=i%5,category=1+i%3,damage=[0,1,3,16777217,2147483647,-2147483648][i//4%6])
 body=''
 for entity in [0,4,8,9,10,11,18]:body+=f'mov ${0x5c8d60+640*entity},%edi\nxor %eax,%eax\nmov $160,%ecx\nrep stosl\n'
 for a,v in [(e,18),(e+4,c['category']),(e+0x4a,1),(e+0x14e,c['flags']),
             (0x5c8d60+18*640+0x4a,2),(0x8ee0de+2*1762+0x32e,c['bonus']),
             (0x4bbd7c,i%2),(d+0x70,c['value']),(d+0x74,c['value']),(d+0x44,c['value'])]:body+=store(a,v)
 for off in [0x10a,0x10e,0x112,0x126]:body+=store(e+off,c['value'])
 for off,v in zip([0x10,0x14,0x18,0x1c,0x20,0x24],[c['damage'],3,c['value'],c['damage'],-5,c['value']]):body+=store(d+off,v)
 body+=f"movw ${c['equipment']},{e+0x48}\n"
 for k in range(4):
  item=0x5c8d60+(8+k)*640
  body+=store(item,[8,10,13,13][k])+store(item+0x56,0x2000000)+store(e+0xba+4*k,8+k if k<c['cargo'] else 0)
 for addr in [0x425de0,0x425d20,0x425e30,0x426220,0x426050,0x425f40,0x425fb0,0x425ef0]:
  body+=f'push $4\nmov ${addr},%eax\ncall *%eax\nadd $4,%esp\nmov %eax,%edx\nmov $4,%ecx\n1: outb %al,$0xe9\nshr $8,%eax\nloop 1b\n'
 data=q.run(body,setup=False,timeout=20)
 assert len(data)==32,(i,data.hex())
 c['result']=list(struct.unpack('<8i',data));c['food']=i%2;cases.append(c)
Path(__file__).with_name('movement').joinpath('original-unit-hud-stats.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original stat sets (8 helpers each)')
