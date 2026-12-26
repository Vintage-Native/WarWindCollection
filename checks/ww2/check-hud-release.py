"""B3: original left-release inspection cleanup 0x472ea7..0x472f1b.

Enters the release handler 0x472e60 at 0x472ea7 (after its coordinate
conversion, which only writes the handler's own stack slots) and stops at
0x472f1b, where routing continues. Real 0x47a4b0, 0x429690 and 0x425940 run.
"""
import json, struct
from pathlib import Path
import qemu_probe as q
def store(a,v):return f'movl ${v & 0xffffffff},{a}\n'
def dump(a,n):return f'mov ${a},%esi\nmov ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n'
ENTS=[0]+list(range(4,16))
end='mov $0xee,%al\noutb %al,$0xe9\n'
for a,n in [(0x5c6d14,4),(0x4c6168,4),(0x4c6170,4),(0x4c6160,4),(0x4c5e7c,4),(0x4c94b8,4),(0x4c5ff0,1),
            (0x716070,16),(0x4c5cf8,351)]:end+=dump(a,n)
for e in ENTS:end+=dump(0x5c8d60+640*e+0x56,4)
end+='movl $1,%eax\noutl %eax,$0xf4\nhlt\n'
q.put(0x207800,q.assemble(end));q.put(0x472f1b,b'\xe9'+struct.pack('<i',0x207800-0x472f1b-5))
cases=[];i=0
for override in [0,9,-3]:
 for portrait in [0x801,0x800,0]:
  for possession in [0x1b,0,2,0x11b]:
   for typ,bonus in [(0,0),(18,4),(32,0),(53,4),(64,0),(65,4)]:
    if (override==0 or portrait!=0x801) and (typ,bonus)!=(18,4):continue
    cases.append(dict(override=override,portrait=portrait,possession=possession,type=typ,bonus=bonus,
                      spell=[4,0x10004,5][i%3],panel=[0,3,9,2][i%4],previous=[9,4,0][i%3],page=i%5,refresh=[0,0x100,0x2f][i%3]))
    i+=1
for c in cases:
 body=''
 for e in ENTS:body+=f'mov ${0x5c8d60+e*640},%edi\nxor %eax,%eax\nmov $160,%ecx\nrep stosl\n'
 body+='mov $0x4c5cf8,%edi\nmov $351,%ecx\nmov $0xa5,%al\nrep stosb\n'
 for e in ENTS:body+=store(0x5c8d60+640*e+0x56,0xffffffff if e in [0,8,10,12,14] else 0x20000004)
 s=0x5c8d60+640*(c['spell']&0xffff)
 body+=store(s,c['type'])+store(s+4,1)+store(s+0x14e,c['bonus'])+store(s+0x56,0x20000000)
 for k in range(6):body+=store(s+0xba+4*k,[8,9,0,11,12,13][k])
 for a,v in [(0x5c6d14,c['override']),(0x4c6178,c['portrait']),(0x4c6168,c['previous']),(0x4c6170,c['panel']),
             (0x4c6160,c['page']),(0x4c5e7c,c['refresh']),(0x716070,1),(0x716074,2),(0x716078,3),(0x71607c,4)]:
  body+=store(a,v)
 body+=f"movl $0x77660000,0x4c94b8\nmovw ${c['possession']},0x4c94b8\nmovl ${c['spell']},0x4c5f70\nmovb $1,0x4c5ff0\n"
 body+='sub $0x40,%esp\nmov $0x472ea7,%eax\njmp *%eax\n'
 data=q.run(body,setup=False,timeout=20)
 assert data[0]==0xee,data[:8];pos=1
 c['after']=list(struct.unpack_from('<6i',data,pos));pos+=24
 c['ready']=data[pos];pos+=1
 c['counters']=list(struct.unpack_from('<4i',data,pos));pos+=16
 c['kinds']=[data[pos+13*k] for k in range(27)];pos+=351
 c['flags']={str(e):struct.unpack_from('<I',data,pos+4*k)[0] for k,e in enumerate(ENTS)};pos+=4*len(ENTS)
 assert pos==len(data),(pos,len(data))
Path(__file__).with_name('movement').joinpath('original-hud-release.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original left-release inspection cleanups')
