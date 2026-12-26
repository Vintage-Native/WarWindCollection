"""Render the first Overlord party’s minimap with the shipped i386 sight routines."""
import sys
from pathlib import Path
import struct
import subprocess

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from game_paths import installation

here = Path(__file__).resolve().parent
app = installation("ww2")
exe = (app / "WARWIND2.EXE").read_bytes()
archive = (app / "DATA/SCENARIO/LEVELS/LEVELS.DAT").read_bytes()
start, end = struct.unpack_from("<II", archive, 52)
level = archive[start:end]
base = 0x100000
memory = bytearray(0x920000 - base)

def put(address, data):
    memory[address-base:address-base+len(data)] = data

# Multiboot address fields, flat protected-mode entry with paging disabled.
magic, flags = 0x1badb002, 0x10000
put(base, struct.pack("<8I", magic, flags, (-magic-flags)&0xffffffff,
                      base, base, base+len(memory), base+len(memory), base+32))
pe = struct.unpack_from("<I", exe, 60)[0]
sections = struct.unpack_from("<H", exe, pe+6)[0]
table = pe+24+struct.unpack_from("<H", exe, pe+20)[0]
for i in range(sections):
    rva, size, offset = struct.unpack_from("<III", exe, table+i*40+12)
    put(0x400000+rva, exe[offset:offset+size])
put(0x4c61a8, struct.pack("<II", 128,128))
put(0x5c6d50, level[523:8715])
put(0x72b190, level[8723:107027])
units = []
pos = 107027
while pos+656 <= len(level) and struct.unpack_from("<I",level,pos+4)[0] == 644:
    entity = struct.unpack_from("<I",level,pos+652)[0]
    put(0x5c8d60+640*entity, level[pos+12:pos+652])
    if struct.unpack_from("<I", level, pos+16)[0] == 1 and struct.unpack_from("<I", level, pos+86)[0] == 1:
        units.append((entity, *struct.unpack_from("<hh", level, pos+90)))
    pos += 652

# RAM-backed 128-byte-pitch surface, with successful DirectDraw Lock/Unlock.
for address, value in [(0x743310,0x200000),(0x200000,0x200100),(0x200164,0x200200),
                       (0x200180,0x200210),(0x743344,0x201000),(0x743330,128),(0x4b7a70,1)]:
    put(address, struct.pack("<I", value))
put(0x200200,bytes.fromhex("31c0c21400"))
put(0x200210,bytes.fromhex("31c0c20800"))
source = ".code32\nmovl $0xf0000,%esp\n"
for entity,x,y in units:
    for arg in (0,1,2,y,x,entity):
        source += f"pushl ${arg}\n"
    source += "movl $0x434af0,%eax\ncall *%eax\naddl $24,%esp\n"
source += """
movl $0x201000,%esi
movl $16384,%ecx
again: lodsb
outb %al,$0xe9
loop again
movl $1,%eax
outl %eax,$0xf4
hlt
"""
obj = here / "minimap.o"
subprocess.run(["clang","-target","i386-pc-none-elf","-c","-x","assembler","-","-o",obj],input=source.encode(),check=True)
elf = obj.read_bytes()
table = struct.unpack_from("<I",elf,32)[0]
stride,count = struct.unpack_from("<HH",elf,46)
for i in range(count):
    _,kind,attrs,_,offset,size = struct.unpack_from("<6I",elf,table+i*stride)
    if kind == 1 and attrs & 4:
        put(base+32,elf[offset:offset+size])
kernel = here / "minimap.multiboot"
kernel.write_bytes(memory)
output = here / "overlord-minimap.bin"
result = subprocess.run(["qemu-system-i386","-accel","tcg","-m","32","-kernel",kernel,
    "-display","none","-monitor","none","-serial","none","-no-reboot","-debugcon",
    "file:"+str(output),"-device","isa-debug-exit,iobase=0xf4,iosize=4"],timeout=20)
assert result.returncode == 3 and output.stat().st_size == 16384
print("Original minimap:",len(units),"friendly units,",sum(bool(v) for v in output.read_bytes()),"colored cells")
