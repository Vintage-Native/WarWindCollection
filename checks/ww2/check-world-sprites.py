"""Log the original world-sprite submissions of the first Overlord mission under QEMU.

Setup matches check-minimap-markers.py: the level is loaded, the high-ground mask is built with
0x482ff0, then the per-frame order runs once: sight reset 0x483070, detection reset 0x483660,
list build 0x47dd30, sight and detection 0x40cb50. Local side 1.

For each requested entity the probe centres the camera (0x743314/0x743318) on it and calls the
world draw dispatcher 0x40d890(category, record, id, record + 0x52) as 0x40cdea does. The queue
inserts are hooked and only logged:
  0x47dab0  sprite record: gfx, frame, x, y, flags, layer, record, category, cell, owner, queue
  0x47dc00  overlay bar (health/progress); its arguments are not decoded here
Mode handling inside 0x477620 is real code: 0x4077d0 computes the mode, mode 2 replaces the gfx
with 0x426320(id), mode 3 sets record flag 8 and mode 4 returns before any insert.

Usage: check-world-sprites.py [id:x:y ...] -- [id[:field=value...] ...]
       check-world-sprites.py --building-sight   (writes minimap-markers/original-building-sight.txt)
       check-world-sprites.py --ghost [id:x:y ...] -- id   (ghost of a removed building, walked twice by 0x49dc00)
Moves before "--" are applied before setup. Each id after "--" is drawn; optional pokes set dword
(field=value) or byte (field=bvalue) entity fields first, e.g. 64:0x126=3:0x214=b0.
Prints one line per insert (with the caller of 0x47dab0) and +0x9a after each dispatch.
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

arguments = sys.argv[1:]
ghost = "--ghost" in arguments
arguments = [a for a in arguments if a != "--ghost"]
if arguments == ["--building-sight"]:
    # One run per guard-4 position over every mission-13 building; a building counts as seen when 0x40d890
    # set +0x9a to 3 (0x491bf0 found its footprint in sight). The launch check reads the result.
    buildings = "14 15 16 17 18 19 25 26 27 28 29 30 31 32 52 53 55 56 57 58 59 60".split()
    rows = []
    for move in ["", "4:91:13", "4:85:26", "4:74:12", "4:64:40", "4:60:8", "4:33:24"]:
        run = subprocess.run([sys.executable, __file__, *([move] if move else []), "--", *buildings],
                             capture_output=True, text=True, check=True)
        seen = [line.split()[0] for line in run.stdout.splitlines() if "+0x9a=3" in line]
        rows.append(" ".join([move or "home", *seen]))
    (here / "minimap-markers").mkdir(exist_ok=True)
    (here / "minimap-markers/original-building-sight.txt").write_text("\n".join(rows) + "\n")
    print("\n".join(rows))
    raise SystemExit
split = arguments.index("--") if "--" in arguments else len(arguments)
moves = [tuple(map(int, a.split(":"))) for a in arguments[:split]]
draws = []
for a in arguments[split+1:]:
    parts = a.split(":")
    pokes = []
    for p in parts[1:]:
        field, value = p.split("=")
        pokes.append((int(field, 0), value.startswith("b"), int(value.lstrip("b"), 0)))
    draws.append((int(parts[0]), pokes))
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
"""
if ghost:
    # --ghost id: mark the building seen (+0x9a = 3), create its ghost with 0x49db60 (the removal paths
    # 0x490e07, 0x43c895 and 0x42f139 call it), then run sight 0x40cb50 again, which clears ghosts under
    # new sight through 0x49dd30, and walk the ghosts with 0x49dc00 around the building.
    entity = draws[0][0]
    record = 0x5c8d60 + 640*entity
    x, y = struct.unpack_from("<hh", get(record + 0x4e, 4))
    source += f"""
movl $3,{record+0x9a}
pushl ${entity}
movl $0x49db60,%eax
call *%eax
addl $4,%esp
movl $0x483070,%eax
call *%eax
movl $0x40cb50,%eax
call *%eax
movl ${max(0, x-12)},0x743314
movl ${max(0, y-10)},0x743318
movb $0xfe,%al
outb %al,$0xe9
movb ${entity},%al
outb %al,$0xe9
movl $0x49dc00,%eax
call *%eax
movb $0xfe,%al
outb %al,$0xe9
movb ${entity},%al
outb %al,$0xe9
movl $0x49dc00,%eax
call *%eax
"""
    draws = []
for entity, pokes in draws:
    record = 0x5c8d60 + 640*entity
    x, y = struct.unpack_from("<hh", get(record + 0x4e, 4))
    for e, mx, my in moves:
        if e == entity:
            x, y = mx, my
    category = struct.unpack_from("<I", get(record + 4, 4))[0]
    for field, byte, value in pokes:
        source += (f"movb ${value},{record+field}\n" if byte else f"movl ${value},{record+field}\n")
    source += f"""
movl ${max(0, x-12)},0x743314
movl ${max(0, y-10)},0x743318
movb $0xfe,%al
outb %al,$0xe9
movb ${entity},%al
outb %al,$0xe9
pushl ${record+0x52}
pushl ${entity}
pushl ${record}
pushl ${category}
movl $0x40d890,%eax
call *%eax
addl $16,%esp
movb $0xfc,%al
outb %al,$0xe9
movl {record+0x9a},%eax
outb %al,$0xe9
shrl $8,%eax
outb %al,$0xe9
shrl $8,%eax
outb %al,$0xe9
shrl $8,%eax
outb %al,$0xe9
"""
source += "movl $1,%eax\noutl %eax,$0xf4\nhlt\n"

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
i, entity, lines = 0, None, []
while i < len(data):
    tag = data[i]
    if tag == 0xfe:
        entity = data[i+1]; i += 2
        lines.append(f"{entity} call")
    elif tag == 0xfd:
        a = struct.unpack_from("<12i", data, i+1); i += 49
        caller, gfx, frame, x, y, fl, layer, rec, cat, cell, owner, queue = a
        lines.append(f"{entity} sprite gfx={gfx & 0xffffffff:#x} frame={frame} x={x} y={y} flags={fl:#x} layer={layer} owner={owner} from={caller - 5:#x}")
    elif tag == 0xfc:
        lines.append(f"{entity} +0x9a={struct.unpack_from('<i', data, i+1)[0]}"); i += 5
    elif tag == 0xfa:
        lines.append(f"{entity} bar"); i += 1
    elif tag == 0xf9:
        lines.append(f"{entity} error"); i += 1
    elif tag == 0xf8:
        raise SystemExit(f"stopped at import {import_names[data[i+1]]}")
    else:
        raise SystemExit(f"unexpected byte {tag:#x} at {i}")
print("\n".join(lines))
