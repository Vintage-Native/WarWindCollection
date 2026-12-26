"""Run the original fog renderer and rasterize its DirectDraw BltFast calls."""
import sys
from pathlib import Path
import struct
import subprocess
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from game_paths import installation

here = Path(__file__).resolve().parent
app = installation("ww2")
exe = (app / "WARWIND2.EXE").read_bytes()
res = (app / "DATA/RES.001").read_bytes()
base = 0x100000
memory = bytearray(0x920000 - base)


def put(address, data):
    start = address - base
    assert start >= 0 and start + len(data) <= len(memory)
    memory[start:start + len(data)] = data


def words(address, *values):
    put(address, struct.pack("<" + "I" * len(values), *values))


magic, flags = 0x1badb002, 0x10000
words(base, magic, flags, (-magic-flags) & 0xffffffff, base, base,
      base+len(memory), base+len(memory), base+32)
pe = struct.unpack_from("<I", exe, 60)[0]
sections = struct.unpack_from("<H", exe, pe+6)[0]
table = pe+24+struct.unpack_from("<H", exe, pe+20)[0]
for i in range(sections):
    rva, size, offset = struct.unpack_from("<III", exe, table+40*i+12)
    put(0x400000+rva, exe[offset:offset+size])

# Recreate the active RES.001 cache and its three already-uploaded frame surfaces.
# The original game resolves handles, frame offsets, dimensions and clipping.
bank = 0x120000
words(0x4dc4ac + 20, bank, bank)
words(0x4dc724, 0x150000)
surfaces = {}
for i in range(3):
    entry = i+4
    start, end = struct.unpack_from("<II", res, 4+4*entry)
    resource = res[start:end]
    relative = 0x1000 + 0x4000*i
    put(bank+relative, resource)
    words(bank+entry*4, relative)
    f = sum(struct.unpack_from("<I", resource, p)[0] for p in (8, 28))
    height, width = struct.unpack_from("<HH", resource, f+12)
    node = 0x150000 + 64*i
    surface = 0x160000 + 64*i
    words(node, 0x80010000+entry, node+16, node+64 if i<2 else 0)
    words(node+16, surface)
    words(surface, 0x170000)
    surfaces[surface] = (width, height, resource[f+16:f+16+width*height])

words(0x8cdcec, 0x160100)
words(0x160100, 0x170000)
put(0x4c5fa0, b'\1')  # HUD visible
put(0x4c67d8, b'\1')  # world fog enabled

# DirectDraw interface doubles. Supply a zero source color key and record
# destination, source surface, clipped RECT and flags at the actual BltFast call.
source = """
.code32
movl $0xf0000, %esp
movl $0x46c3c0, %eax
call *%eax
movl $1, %eax
outl %eax, $0xf4
hlt
.org 0x100
get_key:
movl 12(%esp), %eax
movl $0, (%eax)
movl $0, 4(%eax)
xorl %eax, %eax
ret $12
.org 0x140
blt_fast:
pushl %esi
leal 12(%esp), %esi
movl $12, %ecx
1: lodsb
outb %al,$0xe9
loop 1b
movl 24(%esp), %esi
movl $16, %ecx
2: lodsb
outb %al,$0xe9
loop 2b
leal 28(%esp), %esi
movl $4, %ecx
3: lodsb
outb %al,$0xe9
loop 3b
popl %esi
xorl %eax, %eax
ret $24
"""
words(0x170040, base+32+0x100)
words(0x17001c, base+32+0x140)


def rasterize(calls):
    assert calls and len(calls) % 32 == 0
    pixels = bytearray(480*431)
    for x, y, surface, left, top, right, bottom, flags in struct.iter_unpack("<8I", calls):
        w, h, src = surfaces[surface]
        assert flags == 0x11 and left < right <= w and top < bottom <= h
        assert x >= 8 and y >= 25 and x+right-left <= 488 and y+bottom-top <= 456
        for sy in range(top, bottom):
            dest = (y-25+sy-top)*480 + x-8
            for i, color in enumerate(src[sy*w+left:sy*w+right]):
                if color:
                    pixels[dest+i] = color
    assert set(pixels) == {0, 112}
    return pixels


with tempfile.TemporaryDirectory(dir=here) as scratch:
    scratch = Path(scratch)
    obj = scratch / "callbacks.o"
    subprocess.run(["clang", "-target", "i386-pc-none-elf", "-c", "-x", "assembler",
                    "-", "-o", obj], input=source.encode(), check=True)
    elf = obj.read_bytes()
    table = struct.unpack_from("<I", elf, 32)[0]
    stride, count = struct.unpack_from("<HH", elf, 46)
    for i in range(count):
        _, kind, attrs, _, off, size = struct.unpack_from("<6I", elf, table+i*stride)
        if kind == 1 and attrs & 4:
            put(base+32, elf[off:off+size])

    for name, cx, cy in [("hidden", 0, 0), ("pattern", 3, 5), ("edge", 108, 110)]:
        words(0x743314, cx, cy)
        for y in range(64):
            # 0x4c8bc8 maps the leftmost cell to the high bit of each dword.
            hidden = sum(1 << (x ^ 31) for x in range(64)
                         if name == "hidden" or (x+2*y) % 7 not in (0, 3, 4))
            put(0x4df390+8*y, hidden.to_bytes(8, "little"))
        kernel = scratch / "fog.multiboot"
        kernel.write_bytes(memory)
        trace = scratch / (name+".calls")
        result = subprocess.run(["qemu-system-i386", "-accel", "tcg", "-m", "32",
            "-kernel", kernel, "-display", "none", "-monitor", "none", "-serial", "none",
            "-no-reboot", "-debugcon", "file:"+str(trace), "-device",
            "isa-debug-exit,iobase=0xf4,iosize=4"], timeout=15)
        assert result.returncode == 3
        calls = trace.read_bytes()
        pixels = rasterize(calls)
        (here / ("world-fog-"+name+".bin")).write_bytes(pixels)
        print(name, len(calls)//32, "blits,", pixels.count(112), "fog pixels")
