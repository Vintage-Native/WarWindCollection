"""Run original minimap-marker frames of the first Overlord mission with the shipped i386 code.

Setup: the level is loaded, the high-ground mask 0x4df590 is built with 0x482ff0 (campaign startup
does this at 0x476863; --no-height skips it, as the older harnesses do), then the per-frame order
from 0x46d2c9 runs once: sight reset 0x483070, detection reset 0x483660, list build 0x47dd30,
sight and detection 0x40cb50.

Each frame then repeats what 0x46d283, 0x40cca0 and 0x46ae27 do for markers:
  0x47d9f0(5, 1500, 0x5c44d0)  clear the overlay queue
  0x478a80(entity)             for listed entities in list order, gated as in 0x40cca0: categories
                               1 and 2 without flag 0x20 at +0x56 or 0xad at +0x13a (0x40cdc8),
                               and category 3 (0x40ce6e); other categories never call it
  0x47da40(0x5c44d0)           draw layers 4 down to 0 through 0x479b70; type 4 plots with 0x44d500
The tick 0x5c44bc advances by one per frame, so the layer table 0x4c6ba8 carries over.
The queue insert 0x47dce0 is hooked only to log (entity, x, y, color, layer) before it runs.
0x44d500 draws into a fake DirectDraw surface: 640 x 480, pitch 640, cleared to 0 each frame.

Usage: check-minimap-markers.py [--no-height] [--frames N] [tick] [id:x:y ...]
Each id:x:y moves an entity anchor before setup. Writes into checks/ww2/minimap-markers/ with
<name> = tick<tick>[-f<N>][-<id>at<x>x<y>...][-noheight]:
  original-markers-<name>.txt  queued pixels: "entity x y color layer"; with --frames, "tick ..." first
  original-pixels-<name>.bin   per frame, surface rows 325..479 x columns 500..639 after the draw
  original-state-<name>.bin    0x4df390..0x4e0b98: sight grid, high-ground mask, detection layers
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
REGION_X, REGION_Y, REGION_W, REGION_H = 500, 325, 140, 155

def put(address, data):
    memory[address-base:address-base+len(data)] = data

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

arguments = sys.argv[1:]
height = "--no-height" not in arguments
arguments = [a for a in arguments if a != "--no-height"]
frames = 1
if "--frames" in arguments:
    i = arguments.index("--frames")
    frames = int(arguments[i+1])
    del arguments[i:i+2]
tick = int(arguments[0]) if arguments else 1
moves = [tuple(map(int, arg.split(":"))) for arg in arguments[1:]]
for entity, x, y in moves:
    put(0x5c8d60 + 640*entity + 0x4e, struct.pack("<hh", x, y))

# Memory-backed minimap surface for the sight routines, as in check-minimap.py; local side 1.
for address, value in [(0x743310, 0x200000), (0x200000, 0x200100), (0x200164, 0x200200),
                       (0x200180, 0x200210), (0x743344, 0x201000), (0x743330, 128), (0x4b7a70, 1)]:
    put(address, struct.pack("<I", value))
put(0x200200, bytes.fromhex("31c0c21400"))
put(0x200210, bytes.fromhex("31c0c20800"))
# Back surface for 0x44d500 at [0x8cdcec]: Lock fills lPitch (+0x10) and lpSurface (+0x24).
# It sits above the 16 KB minimap surface at 0x201000, which the sight routines paint into.
for address, value in [(0x8cdcec, 0x206000), (0x206000, 0x206100), (0x206164, 0x206200), (0x206180, 0x206240)]:
    put(address, struct.pack("<I", value))
put(0x206200, bytes.fromhex("8b44240c c7401080020000 c7402400003000 31c0 c21400"))
put(0x206240, bytes.fromhex("31c0c20800"))
# Overlay queue 0x5c44d0: layer heads/tails and 1500 records of 36 bytes; record callback 0x479b70.
put(0x5c44d0 + 0xc, struct.pack("<II", 0x210000, 0x211000))
put(0x4c791c, struct.pack("<I", 0x479b70))
put(0x4c5fa0, b"\x01")
put(0x5c44bc, struct.pack("<I", tick))
put(0x4c8c48, b"\x00")  # detection layers dirty, so 0x483660 resets them

# Hook 0x47dce0: log 0xfd, x-500, y-325, color, layer, then run its first six bytes and continue.
hook = bytes.fromhex(
    "b0fd e6e9"
    "8b442404 2df4010000 e6e9"
    "8b442408 2d45010000 e6e9"
    "8a44240c e6e9"
    "8a442410 e6e9"
    "53 56 8b74241c"
    "e9")
hook += struct.pack("<i", 0x47dce6 - (0x200300 + len(hook) + 4))
put(0x200300, hook)
put(0x47dce0, bytes.fromhex("e9") + struct.pack("<i", 0x200300 - (0x47dce0 + 5)))

source = """.code32
movl $0xf0000,%esp
""" + ("movl $0x482ff0,%eax\ncall *%eax\n" if height else "") + f"""
movl $0x483070,%eax
call *%eax
movl $0x483660,%eax
call *%eax
movl $0x47dd30,%eax
call *%eax
movl $0x40cb50,%eax
call *%eax
movl ${frames},0x1ff000
frame:
movb $0xfc,%al
outb %al,$0xe9
movl 0x5c44bc,%eax
outb %al,$0xe9
pushl $0x5c44d0
pushl $1500
pushl $5
movl $0x47d9f0,%eax
call *%eax
addl $12,%esp
movl 0x4c60fc,%edi
next: testl %edi,%edi
jz drawn
imull $640,%edi,%esi
addl $0x5c8d60,%esi
movl 4(%esi),%eax
cmpl $3,%eax
je queue
cmpl $1,%eax
je unit
cmpl $2,%eax
jne skip
unit:
testl $0x20,0x56(%esi)
jnz skip
cmpl $0xad,0x13a(%esi)
je skip
queue:
movb $0xfe,%al
outb %al,$0xe9
movl %edi,%eax
outb %al,$0xe9
pushl %esi
movl $0x478a80,%eax
call *%eax
addl $4,%esp
skip:
movl 0x96(%esi),%edi
jmp next
drawn:
movl $0x300000,%edi
movl $76800,%ecx
xorl %eax,%eax
rep stosl
pushl $0x5c44d0
movl $0x47da40,%eax
call *%eax
addl $4,%esp
movb $0xfb,%al
outb %al,$0xe9
movl $0x300000+{REGION_Y}*640+{REGION_X},%esi
movl ${REGION_H},%edx
row: movl ${REGION_W},%ecx
pixel: lodsb
outb %al,$0xe9
loop pixel
addl $640-{REGION_W},%esi
decl %edx
jnz row
incl 0x5c44bc
decl 0x1ff000
jnz frame
movl $0x4df390,%esi
movl $0x1808,%ecx
dump: lodsb
outb %al,$0xe9
loop dump
movl $1,%eax
outl %eax,$0xf4
hlt
"""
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
                             "-debugcon", "file:"+str(output), "-device", "isa-debug-exit,iobase=0xf4,iosize=4"],
                            timeout=60)
    data = output.read_bytes()
assert result.returncode == 3, f"exit {result.returncode}, {len(data)} bytes, tail {data[-24:].hex()}"
stream, state = data[:-0x1808], data[-0x1808:]
markers, pixels, calls, i, frame_tick, entity = [], bytearray(), 0, 0, None, None
while i < len(stream):
    tag = stream[i]
    if tag == 0xfc:
        frame_tick = stream[i+1]; i += 2
    elif tag == 0xfe:
        entity = stream[i+1]; calls += 1; i += 2
    elif tag == 0xfd:
        markers.append((frame_tick, entity, *stream[i+1:i+5])); i += 5
    elif tag == 0xfb:
        pixels += stream[i+1:i+1+REGION_W*REGION_H]; i += 1 + REGION_W*REGION_H
    else:
        raise SystemExit(f"unexpected byte {tag:#x} at {i}")
assert len(pixels) == frames * REGION_W * REGION_H
out = here / "minimap-markers"
out.mkdir(exist_ok=True)
name = (f"tick{tick}" + (f"-f{frames}" if frames > 1 else "") + "".join(f"-{e}at{x}x{y}" for e, x, y in moves)
        + ("" if height else "-noheight"))
(out / f"original-markers-{name}.txt").write_text(
    "".join(" ".join(map(str, m if frames > 1 else m[1:])) + "\n" for m in markers))
(out / f"original-pixels-{name}.bin").write_bytes(pixels)
(out / f"original-state-{name}.bin").write_bytes(state)
print(f"Original marker frames {name}: {calls // frames} 0x478a80 calls per frame, {len(markers)} queued pixels,",
      sum(1 for p in pixels if p), "drawn pixels")
