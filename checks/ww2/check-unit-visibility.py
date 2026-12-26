"""Exercise the first world-sprite submission gate using shipped Win32 code on i386."""
import sys
from pathlib import Path
import struct
import subprocess
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from game_paths import installation

here = Path(__file__).resolve().parent
exe = (installation("ww2") / "WARWIND2.EXE").read_bytes()
base = 0x100000
ram = bytearray(0x920000 - base)

def put(address, data):
    ram[address-base:address-base+len(data)] = data

magic, flags = 0x1badb002, 0x10000
put(base, struct.pack("<8I", magic, flags, (-magic-flags) & 0xffffffff,
                      base, base, base+len(ram), base+len(ram), base+32))
pe = struct.unpack_from("<I", exe, 60)[0]
table = pe + 24 + struct.unpack_from("<H", exe, pe+20)[0]
for i in range(struct.unpack_from("<H", exe, pe+6)[0]):
    rva, size, offset = struct.unpack_from("<III", exe, table+40*i+12)
    put(0x400000+rva, exe[offset:offset+size])

# The submitter records one call. Bypass the subsequent independent cell update.
put(0x477620, bytes.fromhex("ff 05 00 00 20 00 c3"))  # increment dword [0x200000]
put(0x46bbf0, b"\xc3")
entity = 0x5c8d60 + 640
put(entity+4, struct.pack("<I", 1))
put(0x4b7a70, struct.pack("<I", 1))
put(0x743314, struct.pack("<II", 0, 0))
source = ".code32\nmovl $0xf0000,%esp\n"
expected = []
for owner in [1, 2]:
    for hidden in [False, True]:
        for x, y in [(4, 6), (5, 7), (6, 7), (5, 8), (28, 7)]:
            # Only coarse cell (2,3) has its hidden bit toggled.
            mask = struct.unpack_from("<I", ram, 0x4c8bc8-base+4*2)[0]
            source += f"""
movl ${owner},{entity+0x4a}
movl ${x+(y<<16)},{entity+0x4e}
movl ${mask if hidden else 0},{0x4df390+8*3}
movl $0,0x200000
pushl ${entity+0x52}
pushl $1
pushl ${entity}
pushl $1
movl $0x40d890,%eax
call *%eax
addl $16,%esp
movl 0x200000,%eax
outb %al,$0xe9
"""
            expected.append(x <= 25 and not (hidden and x//2 == 2 and y//2 == 3))
source += "movl $1,%eax\noutl %eax,$0xf4\nhlt\n"
with tempfile.TemporaryDirectory(dir=here) as directory:
    work = Path(directory)
    obj = work / "probe.o"
    subprocess.run(["clang", "-target", "i386-pc-none-elf", "-c", "-x", "assembler", "-", "-o", obj],
                   input=source.encode(), check=True)
    elf = obj.read_bytes()
    table = struct.unpack_from("<I", elf, 32)[0]
    stride, count = struct.unpack_from("<HH", elf, 46)
    for i in range(count):
        _, kind, attrs, _, offset, size = struct.unpack_from("<6I", elf, table+stride*i)
        if kind == 1 and attrs & 4:
            put(base+32, elf[offset:offset+size])
    kernel = work / "probe.multiboot"
    output = work / "result.bin"
    kernel.write_bytes(ram)
    result = subprocess.run(["qemu-system-i386", "-accel", "tcg", "-m", "32", "-kernel", kernel,
                             "-display", "none", "-monitor", "none", "-serial", "none", "-no-reboot",
                             "-debugcon", "file:"+str(output), "-device", "isa-debug-exit,iobase=0xf4,iosize=4"],
                            timeout=20)
    assert result.returncode == 3 and output.read_bytes() == bytes(expected)
print(f"Verified {len(expected)} original category-1 sprite submission decisions")
