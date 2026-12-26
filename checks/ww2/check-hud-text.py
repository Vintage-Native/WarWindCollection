"""Original centered text, real font measurement and signed-word glyph positions."""
import json,struct
from pathlib import Path
import qemu_probe as q
def store(a,v):return f'movl ${v&0xffffffff},{a}\n'
archive=(q.app/'DATA/RES.001').read_bytes()
q.put(0x448df0,q.assemble('mov 0x210000,%eax\nret'))
q.put(0x44be50,q.assemble('pushal\nmov $0xa1,%al\noutb %al,$0xe9\nlea 36(%esp),%esi\nmov $20,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\npopal\nret'))
texts=['','ABC','-2147483648','A very long leader name exceeding the width','W'*80]
cases=[]
for font in [0x36c,0x36d]:
 a,b=struct.unpack_from('<II',archive,4+4*font);q.put(0x300000,archive[a:b])
 for text in texts:
  q.put(0x220000,text.encode()+b'\0')
  for x,width in [(506,108),(37,98),(379,98),(-32768,1),(32767,0),(5,-3)]:
   body=store(0x210000,0x300000)+f'push ${0x80010000+font}\nmov $0x44c460,%eax\ncall *%eax\nadd $4,%esp\n'
   body+=f'push $0x220000\npush ${width}\npush $7\npush ${x}\nmov $0x44c6d0,%eax\ncall *%eax\nadd $16,%esp\n'
   data=q.run(body,setup=False,timeout=20);glyphs=[]
   for pos in range(0,len(data),21):
    assert data[pos]==0xa1
    bank,code,gx,gy,flags=struct.unpack_from('<Iiiii',data,pos+1)
    assert bank==0x80010000+font and flags==0
    glyphs.append([code&255,gx,gy])
   cases.append(dict(font=font,text=text,x=x,y=7,width=width,glyphs=glyphs))
Path(__file__).with_name('movement').joinpath('original-hud-text.json').write_text(json.dumps(cases,separators=(',',':'))+'\n')
print('Captured',len(cases),'original centered text glyph sequences')
