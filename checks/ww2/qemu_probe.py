"""Shared QEMU probe for the original WARWIND2.EXE (2.0.0.4) code.

Importing builds a multiboot memory image of the first Overlord mission (archive level 13; the QEMU_LEVEL
environment variable selects another LEVELS.DAT entry or a .LVL file): the PE
sections, the level's terrain, cells and entity records, a memory-backed minimap surface, local side 1,
the sprite-insert hooks (tags 0xfd, 0xfa, 0xf9), stand-ins for the Windows imports the world update
needs (any other import reports tag 0xf8 and its index) and a stub for the DirectDraw blit 0x44a590.

run(body) assembles SETUP (high-ground mask, sight and detection resets, list build, sight 0x40cb50)
followed by `body`, runs it under qemu-system-i386 and returns the bytes written to port 0xe9. The
guest exits through isa-debug-exit; `run` checks that it got there.
"""
import os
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
# QEMU_LEVEL selects another level: a LEVELS.DAT entry index, or a .LVL path relative to the app directory.
# The default is entry 12, archive level 13.
choice = os.environ.get("QEMU_LEVEL", "12")
if choice.isdigit():
    start, end = struct.unpack_from("<II", archive, 4 + 4 * int(choice))
    level = archive[start:end]
else:
    level = (app / choice).read_bytes()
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
present = set()
while pos + 656 <= len(level) and struct.unpack_from("<I", level, pos+4)[0] == 644:
    present.add(struct.unpack_from("<I", level, pos+652)[0])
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

SETUP = """.code32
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


for address in [0x44a590]:
    put(address, bytes.fromhex("31c0c3"))


def assemble(source):
    """The .text bytes of a position-independent 32-bit AT&T `source`."""
    with tempfile.TemporaryDirectory(dir=here) as directory:
        obj = Path(directory) / "snippet.o"
        subprocess.run(["clang", "-target", "i386-pc-none-elf", "-c", "-x", "assembler", "-", "-o", obj],
                       input=(".code32\n" + source).encode(), check=True)
        elf = obj.read_bytes()
    sh = struct.unpack_from("<I", elf, 32)[0]
    stride, count = struct.unpack_from("<HH", elf, 46)
    for i in range(count):
        _, kind, attrs, _, offset, size = struct.unpack_from("<6I", elf, sh+stride*i)
        if kind == 1 and attrs & 4:
            return elf[offset:offset+size]
    raise RuntimeError("no .text section")


# The CRT heap is never initialised in this image, so the CRT malloc 0x4a8290 would return garbage. The unit
# update 0x432a70 calls it directly at 0x43398b, in the tail it reaches unless +0x56 has bit 0x20 (0x4338a6; the
# drowning code at 0x433940 falls into it): a 0xcc-byte list that 0x40dc20 fills and the CRT free 0x4a7b60
# releases at 0x433b49. The game's wrapper 0x4488d0 also calls it when a probe leaves the wrapper in place.
# Serve it from a bump region between the end of the image (0x920000) and the import stand-ins' heap at 0xa00000,
# below the probes' own bump allocator at 0x200400 (from 0xc00000). The CRT free releases only the last block:
# 0x433b49 frees the list before anything else allocates, and the tail runs about 49,500 times in one 300-frame
# unit-order scenario. An overflow stops the guest with exit code 5. The stubs and their state (next block at
# 0x205ff8, last block at 0x205ffc) live at 0x205000-0x205fff, past the 128 × 128 minimap surface the setup
# points 0x743344 at (0x201000-0x204fff), which the game draws into.
CRT_HEAP, CRT_HEAP_END = 0x920000, 0xa00000
put(0x205000, assemble(f"""mov 0x205ff8,%eax
test %eax,%eax
jnz 1f
mov ${CRT_HEAP},%eax
1: mov 4(%esp),%ecx
add $15,%ecx
and $-16,%ecx
lea (%eax,%ecx),%edx
cmp ${CRT_HEAP_END},%edx
ja 2f
mov %edx,0x205ff8
mov %eax,0x205ffc
ret
2: movl $2,%eax
outl %eax,$0xf4
hlt
"""))
put(0x205040, assemble("""mov 4(%esp),%eax
test %eax,%eax
jz 1f
cmp 0x205ffc,%eax
jne 1f
mov %eax,0x205ff8
movl $0,0x205ffc
1: ret
"""))
put(0x4a8290, b"\xe9" + struct.pack("<i", 0x205000 - (0x4a8290 + 5)))
put(0x4a7b60, b"\xe9" + struct.pack("<i", 0x205040 - (0x4a7b60 + 5)))

# Diagnostic (QEMU_COUNT_MALLOC=file): count entries to the CRT malloc 0x4a8290 per call site (up to 8 return
# addresses at 0x205f80, then the total at 0x205ff0); run() appends them to the file and strips them from the
# output it returns.
COUNT_MALLOC = os.environ.get("QEMU_COUNT_MALLOC")
MALLOC_TABLE = 0x74
if COUNT_MALLOC:
    put(0x205080, assemble("""push %eax
push %ecx
mov 8(%esp),%eax
mov $0x205f80,%ecx
1: cmpl %eax,(%ecx)
je 3f
cmpl $0,(%ecx)
je 2f
add $8,%ecx
cmp $0x205fc0,%ecx
jb 1b
jmp 4f
2: mov %eax,(%ecx)
3: incl 4(%ecx)
4: pop %ecx
pop %eax
incl 0x205ff0
push $0x205000
ret
"""))
    put(0x4a8290, b"\xe9" + struct.pack("<i", 0x205080 - (0x4a8290 + 5)))


# Diagnostic (QEMU_STATUS_LOG=file): count calls of the status add 0x40a590(e, time, kind) at 0x205f40: all calls,
# calls with e >= 0x800 (a biased ID), and biased calls of kind 0 or 2 (the kinds whose removal at 0x40ace9 writes
# a flag through the raw ID), then the last biased kind. run() appends them to the file and strips them.
STATUS_LOG = os.environ.get("QEMU_STATUS_LOG")
if STATUS_LOG:
    put(0x205e00, assemble("""incl 0x205f40
cmpl $0x800,4(%esp)
jl 1f
incl 0x205f44
push %eax
mov 0x10(%esp),%eax
mov %eax,0x205f4c
cmp $0,%eax
je 2f
cmp $2,%eax
jne 3f
2: incl 0x205f48
3: pop %eax
1: push %esi
push %edi
mov 0x14(%esp),%esi
push $0x40a596
ret
"""))
    put(0x40a590, b"\xe9" + struct.pack("<i", 0x205e00 - (0x40a590 + 5)) + b"\x90")


def run(body, setup=True, trace_log=None, timeout=300, partial=False):
    """Assemble and run `body` (AT&T syntax, 32-bit) after the standard setup; return the port-0xe9 bytes.

    With partial=True a timeout is not an error: it returns (bytes written so far, False) instead, and
    (bytes, True) on a normal exit."""
    tail = f"movl $0x205f80,%esi\nmovl ${MALLOC_TABLE},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n" if COUNT_MALLOC else ""
    if STATUS_LOG:
        tail = "movl $0x205f40,%esi\nmovl $16,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n" + tail
    source = (SETUP if setup else ".code32\nmovl $0xf0000,%esp\n") + body + tail + "movl $1,%eax\noutl %eax,$0xf4\nhlt\n"
    with tempfile.TemporaryDirectory(dir=here) as directory:
        work = Path(directory)
        obj = work / "probe.o"
        subprocess.run(["clang", "-target", "i386-pc-none-elf", "-c", "-x", "assembler", "-", "-o", obj],
                       input=source.encode(), check=True)
        elf = obj.read_bytes()
        sh = struct.unpack_from("<I", elf, 32)[0]
        stride, count = struct.unpack_from("<HH", elf, 46)
        image = bytearray(memory)
        for i in range(count):
            _, kind, attrs, _, offset, size = struct.unpack_from("<6I", elf, sh+stride*i)
            if kind == 1 and attrs & 4:
                image[32:32+size] = elf[offset:offset+size]
        kernel = work / "probe.multiboot"
        output = work / "result.bin"
        kernel.write_bytes(image)
        # QEMU_MEMORY (MB, default 32): probes whose bump allocations are never restarted need more.
        command = ["qemu-system-i386", "-accel", "tcg", "-m", os.environ.get("QEMU_MEMORY", "32"), "-kernel", kernel,
                                 "-display", "none", "-monitor", "none", "-serial", "none", "-no-reboot",
                                 "-debugcon", "file:"+str(output), "-device", "isa-debug-exit,iobase=0xf4,iosize=4",
                                 *(["-d", "int,cpu_reset,exec,nochain", "-D", str(trace_log)] if trace_log else [])]
        try:
            result = subprocess.run(command, timeout=timeout)
        except subprocess.TimeoutExpired:
            if not partial:
                raise
            return output.read_bytes(), False
        data = output.read_bytes()
    if result.returncode != 3:
        tail = data[-4:].hex()
        if len(data) >= 2 and data[-2] == 0xf8:
            raise RuntimeError(f"guest stopped at import {import_names[data[-1]]}")
        raise RuntimeError(f"guest exit {result.returncode} after {len(data)} bytes (tail {tail})")
    if COUNT_MALLOC and len(data) >= MALLOC_TABLE:
        table = data[-MALLOC_TABLE:]
        sites = " ".join(f"{a:x}:{n}" for a, n in struct.iter_unpack("<II", table[:64]) if a)
        with open(COUNT_MALLOC, "a") as log:
            log.write(f"{sys.argv[0]} {' '.join(sys.argv[1:])}: {struct.unpack_from('<i', table, 0x70)[0]} {sites}\n")
        data = data[:-MALLOC_TABLE]
    if STATUS_LOG and len(data) >= 16:
        calls, biased, flagged, kind = struct.unpack_from("<4i", data, len(data) - 16)
        with open(STATUS_LOG, "a") as log:
            log.write(f"{sys.argv[0]} {' '.join(sys.argv[1:])}: calls {calls} biased {biased} biased kind 0/2 {flagged} last biased kind {kind}\n")
        data = data[:-16]
    return (data, True) if partial else data
