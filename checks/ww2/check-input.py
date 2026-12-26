"""Feed original mouse messages to the first Overlord mission under QEMU and report what they change.

Setup matches check-world-sprites.py: level, high-ground mask, sight and detection resets, list build,
sight 0x40cb50, local side 1, camera (0, 0), the sprite-insert hooks and the import stand-ins.

Each event is a call into the campaign mission message handlers as 0x477092-0x477108 dispatch them:
  down:x:y   WM_LBUTTONDOWN  0x4c67c0 = 1, 0x4740c0(lParam)
  up:x:y     WM_LBUTTONUP    0x4c67c0 = 0, 0x472e60(wParam 0, lParam)
  rdown:x:y  WM_RBUTTONDOWN  0x4c67c4 = 1, 0x476a80(lParam)
  rup:x:y    WM_RBUTTONUP    0x4c67c4 = 0, 0x4741e0(wParam 0, lParam)
  camera:x:y set the camera cell 0x743314/0x743318
  world      one 0x40cca0 world update, the path-request pass 0x49e650 the mission loop runs after
             it (0x46fdf7), the tick advance and the campaign reseed
  frame      the per-frame input routine 0x46dca0 (called at 0x46ff1f), with the cursor words
             0x4dc0e1/0x4dc0e3 at the last event position
lParam is x | y << 16 in screen pixels. After every event the probe dumps the entity table
0x5c8d60 (slots 0..127, 640 bytes each) and 0x4c4000..0x4c8000, and prints the changed fields.

Usage: check-input.py event [event ...]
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

trace = "--trace" in sys.argv
events = [e for e in sys.argv[1:] if e != "--trace"]
# Drawing-only helpers that call DirectDraw objects the probe does not create; they return 0.
for address in [0x44a590]:
    put(address, bytes.fromhex("31c0c3"))
DUMPS = [(0x5c8d60, 128*640), (0x4c4000, 0x4000)]
def dump_asm():
    out = "movb $0xfb,%al\noutb %al,$0xe9\n"
    for address, size in DUMPS:
        out += f"movl ${address},%esi\nmovl ${size},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
    return out
source += dump_asm()
for event in events:
    kind, *xy = event.split(":")
    x, y = (int(xy[0]), int(xy[1])) if xy else (0, 0)
    lparam = (x & 0xffff) | (y << 16)
    if xy:
        # Cursor words read by 0x44c240 for the per-frame routines.
        source += f"movw ${x},0x4dc0e1\nmovw ${y},0x4dc0e3\n"
    if kind == "down":
        source += f"movl $1,0x4c67c0\npushl ${lparam}\nmovl $0x4740c0,%eax\ncall *%eax\naddl $4,%esp\n"
    elif kind == "up":
        source += f"movl $0,0x4c67c0\npushl ${lparam}\npushl $0\nmovl $0x472e60,%eax\ncall *%eax\naddl $8,%esp\n"
    elif kind == "rdown":
        source += f"movl $1,0x4c67c4\npushl ${lparam}\nmovl $0x476a80,%eax\ncall *%eax\naddl $4,%esp\n"
    elif kind == "rup":
        source += f"movl $0,0x4c67c4\npushl ${lparam}\npushl $0\nmovl $0x4741e0,%eax\ncall *%eax\naddl $8,%esp\n"
    elif kind == "camera":
        source += f"movl ${x},0x743314\nmovl ${y},0x743318\n"
    elif kind == "world":
        # One game frame of world state: tick, overlay queue reset, 0x40cca0, then the campaign reseed.
        source += ("incl 0x5c44bc\npushl $0x5c44d0\npushl $1500\npushl $5\nmovl $0x47d9f0,%eax\ncall *%eax\naddl $12,%esp\n"
                   "movl $0x40cca0,%eax\ncall *%eax\nmovl $0x49e650,%eax\ncall *%eax\nmovl $0x43a150,%eax\ncall *%eax\naddl 0x4c5e80,%eax\n"
                   "pushl %eax\nmovl $0x4a7960,%eax\ncall *%eax\naddl $4,%esp\n")
    elif kind == "frame":
        source += "movl $0x46dca0,%eax\ncall *%eax\n"
    else:
        raise SystemExit("unknown event " + event)
    source += dump_asm()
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
                             "-debugcon", "file:"+str(output), "-device", "isa-debug-exit,iobase=0xf4,iosize=4",
                             *(["-d", "int,cpu_reset,exec,nochain", "-D", str(here / "input-trace.log")] if trace else [])],
                            timeout=300)
    data = output.read_bytes()
total = sum(size for _, size in DUMPS)
snapshots, log, i = [], [], 0
while i < len(data):
    tag = data[i]
    if tag == 0xfb:
        snapshots.append(data[i+1:i+1+total]); i += 1 + total
    elif tag == 0xfd:
        log.append(("sprite", struct.unpack_from("<12i", data, i+1))); i += 49
    elif tag in (0xfa, 0xf9):
        log.append(("bar" if tag == 0xfa else "error", ())); i += 1
    elif tag == 0xf8:
        raise SystemExit(f"stopped at import {import_names[data[i+1]]} after {len(snapshots) - 1} events")
    else:
        raise SystemExit(f"unexpected byte {tag:#x} at {i}")
complete = result.returncode == 3 and len(snapshots) == len(events) + 1
for n, event in enumerate(events[:len(snapshots) - 1], 1):
    before, after = snapshots[n-1], snapshots[n]
    print(f"== {event}")
    offset = 0
    for address, size in DUMPS:
        for j in range(0, size, 4):
            a, b = before[offset+j:offset+j+4], after[offset+j:offset+j+4]
            if a != b:
                where = address + j
                label = f"entity {(where - 0x5c8d60)//640} +{(where - 0x5c8d60) % 640:#x}" if address == 0x5c8d60 else f"{where:#x}"
                print(f"  {label}: {a.hex()} -> {b.hex()}")
        offset += size
if not complete:
    raise SystemExit(f"guest stopped during {events[len(snapshots) - 1]!r} (exit {result.returncode})")
