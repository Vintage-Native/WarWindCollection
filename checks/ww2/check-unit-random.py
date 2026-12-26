"""Run the original world update 0x40cca0 for consecutive frames and dump each unit's byte +0x214.

Setup matches check-world-sprites.py (level, high-ground mask, sight and detection resets, list build,
0x40cb50, sprite-insert hooks), plus stand-ins for the Windows imports the update reaches: timeGetTime
returns 0, VirtualAlloc and HeapAlloc bump-allocate from 0xa00000, the free calls succeed, and any other
import reports its name and stops the guest.

Each frame: reset the overlay queue, advance the tick, run 0x40cca0, then reseed rand exactly as 0x46cf60
does with 0x43a150() + [0x4c5e80] (both 0 in the campaign). +0x214 is the seventh of the seven rand
draws 0x40cd33 makes for every category-1/2 entity; 0x407849 turns mode 4 into 3 while it is 0.

Usage: check-unit-random.py [frames] [--trace]
Prints +0x214 per listed entity per tick. With 4 frames the values differ between ticks, because the
rest of the world update draws from the same stream in state-dependent amounts.
"""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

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

def get(address, size):
    return bytes(memory[address-base:address-base+size])

magic, flags = 0x1badb002, 0x10000
put(base, struct.pack("<8I", magic, flags, (-magic-flags) & 0xffffffff,
                      base, base, base+len(memory), base+len(memory), base+32))
pe = struct.unpack_from("<I", exe, 60)[0]
table = pe + 24 + struct.unpack_from("<H", exe, pe+20)[0]
for i in range(struct.unpack_from("<H", exe, pe+6)[0]):
    rva, size, offset = struct.unpack_from("<III", exe, table+40*i+12)
    put(0x400000+rva, exe[offset:offset+size])
put(0x4c61a8, struct.pack("<II", 128, 128))
put(0x5c6d50, level[523:8715])
put(0x72b190, level[8723:107027])
pos = 107027
while pos + 656 <= len(level) and struct.unpack_from("<I", level, pos+4)[0] == 644:
    put(0x5c8d60 + 640*struct.unpack_from("<I", level, pos+652)[0], level[pos+12:pos+652])
    pos += 652

frames = int(sys.argv[1]) if len(sys.argv) > 1 and sys.argv[1].isdigit() else 3
moves = []
for entity, x, y in moves:
    put(0x5c8d60 + 640*entity + 0x4e, struct.pack("<hh", x, y))

for address, value in [(0x743310, 0x200000), (0x200000, 0x200100), (0x200164, 0x200200),
                       (0x200180, 0x200210), (0x743344, 0x201000), (0x743330, 128), (0x4b7a70, 1)]:
    put(address, struct.pack("<I", value))
put(0x200200, bytes.fromhex("31c0c21400"))
put(0x200210, bytes.fromhex("31c0c20800"))
put(0x4c5fa0, b"\x01")
put(0x5c44bc, struct.pack("<I", 1))
put(0x4c8c48, b"\x00")

# 0x47dab0 hook: tag 0xfd, the return address, then its 11 dword arguments.
put(0x200300, bytes.fromhex("56 b0fd e6e9 8d742404 b930000000 ac e6e9 e2fb 5e c3"))
put(0x47dab0, bytes.fromhex("e9") + struct.pack("<i", 0x200300 - (0x47dab0 + 5)))
# 0x47dc00 hook: tag 0xfa only.
put(0x200340, bytes.fromhex("b0fa e6e9 c3"))
put(0x47dc00, bytes.fromhex("e9") + struct.pack("<i", 0x200340 - (0x47dc00 + 5)))
# Fatal-error reporter: tag 0xf9 and return, so a reached error is visible instead of fatal.
put(0x200360, bytes.fromhex("b0f9 e6e9 c3"))
put(0x448680, bytes.fromhex("e9") + struct.pack("<i", 0x200360 - (0x448680 + 5)))


# Import slots: every IAT entry reports its index (tag 0xf8) and stops the guest, except the imports the
# world update is known to need, which get minimal stand-ins.
pe_offset = struct.unpack_from("<I", exe, 60)[0]
sections = []
section_table = pe_offset + 24 + struct.unpack_from("<H", exe, pe_offset+20)[0]
for i in range(struct.unpack_from("<H", exe, pe_offset+6)[0]):
    _, rva, size, offset = struct.unpack_from("<IIII", exe, section_table+40*i+8)
    sections.append((rva, size, offset))
def file_offset(rva):
    for r, size, offset in sections:
        if r <= rva < r + max(size, 1):
            return offset + rva - r
imports = {}
descriptor = file_offset(struct.unpack_from("<I", exe, pe_offset+24+104)[0])
while struct.unpack_from("<5I", exe, descriptor)[3]:
    lookup, _, _, _, iat = struct.unpack_from("<5I", exe, descriptor)
    k = 0
    while (entry := struct.unpack_from("<I", exe, file_offset(lookup or iat)+4*k)[0]):
        name = exe[file_offset(entry)+2:exe.index(b"\0", file_offset(entry)+2)].decode() if not entry & 0x80000000 else f"#{entry & 0xffff}"
        imports[0x400000+iat+4*k] = name
        k += 1
    descriptor += 20
known = {
    "timeGetTime": "31c0c3",
    # Bump allocator from 0xa00000 in 4 KB steps; stdcall, four arguments.
    "VirtualFree": "b801000000c20c00",
    "HeapFree": "b801000000c20c00",
    "GetProcessHeap": "b801000000c3",
    # Same bump allocator for HeapAlloc(heap, flags, size); stdcall, three arguments.
    "HeapAlloc": "a1f07f200085c07505b80000a0008b4c240c83c10f83e1f08d14088915f07f2000c20c00",
    "VirtualAlloc": "a1f07f200085c07505b80000a0008b4c240881c1ff0f000081e100f0ffff8d140889 15f07f2000c21000".replace(" ", ""),
}
for n, (slot, name) in enumerate(sorted(imports.items())):
    stub = 0x208000 + 64*n
    code = bytes.fromhex(known[name]) if name in known else bytes.fromhex("b0f8e6e9") + bytes([0xb0, n & 0xff, 0xe6, 0xe9]) + bytes.fromhex("b801000000e7f4f4")
    put(stub, code)
    put(slot, struct.pack("<I", stub))
import_names = [name for _, name in sorted(imports.items())]

# Per frame: the world update 0x40cca0, then the reseed of 0x46cf60-0x46cf6c: srand(0x43a150() + [0x4c5e80]).
# After each frame, dump +0x214 for entity slots 1..99 and the seed 0x4d0f58.
source = """.code32
movl $0xf0000,%esp
movl $0x482ff0,%eax
call *%eax
movl $0x483070,%eax
call *%eax
movl $0x483660,%eax
call *%eax
movl $0x47dd30,%eax
call *%eax
movl $0x40cb50,%eax
call *%eax
pushl $0
movl $0x4a7960,%eax
call *%eax
addl $4,%esp
""" + "".join(f"""
movl $0x47d9f0,%eax
pushl $0x5c44d0
pushl $1500
pushl $5
call *%eax
addl $12,%esp
incl 0x5c44bc
movl $0x40cca0,%eax
call *%eax
movl $0x43a150,%eax
call *%eax
addl 0x4c5e80,%eax
pushl %eax
movl $0x4a7960,%eax
call *%eax
addl $4,%esp
movb $0xfb,%al
outb %al,$0xe9
movl $0x5c8d60+0x214,%esi
movl $100,%ecx
1: movb (%esi),%al
outb %al,$0xe9
addl $640,%esi
loop 1b
""" for _ in range(frames)) + "movl $1,%eax\noutl %eax,$0xf4\nhlt\n"
with tempfile.TemporaryDirectory(dir=here) as directory:
    work = Path(directory)
    obj = work / "probe.o"
    subprocess.run(["clang", "-target", "i386-pc-none-elf", "-c", "-x", "assembler", "-", "-o", obj],
                   input=source.encode(), check=True)
    elf = obj.read_bytes()
    sh = struct.unpack_from("<I", elf, 32)[0]
    stride, count = struct.unpack_from("<HH", elf, 46)
    for i in range(count):
        _, kind, attrs, _, offset, size = struct.unpack_from("<6I", elf, sh+stride*i)
        if kind == 1 and attrs & 4:
            put(base+32, elf[offset:offset+size])
    kernel = work / "probe.multiboot"
    output = work / "result.bin"
    kernel.write_bytes(memory)
    result = subprocess.run(["qemu-system-i386", "-accel", "tcg", "-m", "32", "-kernel", kernel,
                             "-display", "none", "-monitor", "none", "-serial", "none", "-no-reboot",
                             "-debugcon", "file:"+str(output), "-device", "isa-debug-exit,iobase=0xf4,iosize=4",
                             *(["-d", "int,cpu_reset,exec,nochain", "-D", str(here / "random-trace.log")] if "--trace" in sys.argv else [])],
                            timeout=120)
    data = output.read_bytes()
frames_seen, i, inserts, errors = [], 0, 0, 0
while i < len(data):
    tag = data[i]
    if tag == 0xfb:
        frames_seen.append(data[i+1:i+101]); i += 101
    elif tag == 0xfd:
        inserts += 1; i += 49
    elif tag == 0xfa:
        i += 1
    elif tag == 0xf9:
        errors += 1; i += 1
    elif tag == 0xf8:
        raise SystemExit(f"stopped at import {import_names[data[i+1]]}")
    else:
        raise SystemExit(f"unexpected byte {tag:#x} at {i}")
assert result.returncode == 3 and len(frames_seen) == frames, f"exit {result.returncode}, {len(frames_seen)} frames"
print(f"{frames} frames of 0x40cca0, {inserts} sprite inserts, {errors} error reports")
listed = [e for e in range(1, 100) if any(f[e] for f in frames_seen)]
for n, frame in enumerate(frames_seen, 1):
    print(f"tick {n} +0x214:", " ".join(f"{e}:{frame[e]}" for e in listed))
print("identical across frames:", all(f == frames_seen[0] for f in frames_seen))
