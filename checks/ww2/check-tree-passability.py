import sys,struct
sys.path.insert(0,'checks')
import qemu_probe as q
# Force the tile under (12,8) to one known ground subcell, then call the
# entire original terrain classification function with each scenery ID.
x,y=12,8
tile=(y//4)*32+x//4
q.put(0x5c6d50+8*tile,struct.pack('<I',0))
q.put(0x4c70b8,bytes([1])*16)
body=''
for sid in list(range(9))+[25,26,27,36,370]:
 body+=f'''movl ${sid},{0x72b192+6*(128*y+x)}
pushl ${y}
pushl ${x}
mov $0x47c6e0,%eax
call *%eax
add $8,%esp
outb %al,$0xe9
'''
raw=q.run(body,setup=False,timeout=15)
for sid,v in zip(list(range(9))+[25,26,27,36,370],raw):
 print(sid,'passable' if v else 'blocked', 'table',q.get(0x4c77a8+sid,1)[0] if sid<370 else '-')
assert list(raw)==[1]*12+[0,1], list(raw)
print('Verified: resource scenery0..8 and harvested25..27 allow ground movement; scenery36 blocks it.')
