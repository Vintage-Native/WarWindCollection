"""Run the shipped ordinary-ground predicate on Three Rivers under a bare i386 CPU."""
from pathlib import Path
import sys
import struct
import subprocess

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from game_paths import installation

here = Path(__file__).resolve().parent
app = installation("ww2")
exe = (app / "WARWIND2.EXE").read_bytes()
name = sys.argv[1] if len(sys.argv) > 1 else "3RIVERS"
level = (app / "DATA/NETWORK" / (name + ".LVL")).read_bytes()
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
pos = 107027
while pos+656 <= len(level) and struct.unpack_from("<I",level,pos+4)[0] == 644:
    entity = struct.unpack_from("<I",level,pos+652)[0]
    put(0x5c8d60+640*entity, level[pos+12:pos+652])
    pos += 652
# Each call receives (-1, pointer to packed x/y, 0), as in 0x465d40.
source = """
.code32
movl $0xf0000, %esp
xorl %esi,%esi
again:
movl %esi,%eax
andl $127,%eax
movl %esi,%edx
shrl $7,%edx
shll $16,%edx
orl %edx,%eax
pushl %eax
movl %esp,%ecx
pushl $0
pushl %ecx
pushl $-1
movl $0x409410,%eax
call *%eax
addl $16,%esp
outb %al,$0xe9
incl %esi
cmpl $16384,%esi
jne again
movl $1,%eax
outl %eax,$0xf4
hlt
"""
obj = here / "predicate.o"
subprocess.run(["clang","-target","i386-pc-none-elf","-c","-x","assembler","-","-o",obj],input=source.encode(),check=True)
elf = obj.read_bytes()
table = struct.unpack_from("<I",elf,32)[0]
stride,count = struct.unpack_from("<HH",elf,46)
for i in range(count):
    _,kind,attrs,_,offset,size = struct.unpack_from("<6I",elf,table+i*stride)
    if kind == 1 and attrs & 4:
        put(base+32,elf[offset:offset+size])
kernel = here / "predicate.multiboot"
kernel.write_bytes(memory)
output = here / (name + "-original-ground.bin")
result = subprocess.run(["qemu-system-i386","-accel","tcg","-m","32","-kernel",kernel,
    "-display","none","-monitor","none","-serial","none","-no-reboot","-debugcon",
    "file:"+str(output),"-device","isa-debug-exit,iobase=0xf4,iosize=4"],timeout=20)
assert result.returncode == 3 and output.stat().st_size == 16384
print("Original predicate accepted",sum(output.read_bytes()),"cells")
