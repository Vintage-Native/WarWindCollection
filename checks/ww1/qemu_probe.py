"""Bare-metal QEMU probe for the original WW.EXE 1.2 code.

Importing builds a multiboot memory image: WW.EXE's sections mapped at image base + RVA by their raw
sizes (Watcom wrote VirtualSize 0), `.bss` zero-filled, and every import address table slot pointing at
a trap that reports tag 0xf8 and the import's index, except the imports a probed path is known to need,
which get minimal stand-ins (`KNOWN`). The Watcom CRT `malloc` 0x49a397 and `free` 0x49a486 are served
by the probe (a bump allocator), because the CRT heap is never initialised here.

run(body) assembles `body` (AT&T syntax, 32-bit) after SETUP, runs it under qemu-system-i386 and returns
the bytes written to port 0xe9. The guest exits through isa-debug-exit; `run` checks that it got there.

Memory layout of the guest (physical = virtual, no paging):

    0x100000  multiboot header, then the probe code (SETUP + body)
    0x1ff000  top of the probe stack
    0x200000  import stand-ins, 64 bytes each, in IAT slot order
    0x1ff004  saved multiboot information pointer (MBI), 0x1ff008 first module's address (MODULE0)
    0x2f0000  CRT malloc/free stand-ins and their state (0x2f0ff4 end, 0x2f0ff8 next, 0x2f0ffc last)
    0x410000  WW.EXE: BEGTEXT, DGROUP 0x4b0000, .bss 0x4c0000, .idata 0x620000, .reloc, .rsrc
    0x651000… multiboot modules (archives), placed by QEMU after the image
    heap      CRT heap served by the stand-ins: from 0x700000 or after the last module, to the end of
              memory (QEMU_MEMORY, default 32 MB)

Level loading is not part of the probe yet (TASKS 0.2 and 1.2 first).
"""
import hashlib
import os
import sys
from pathlib import Path
import struct
import subprocess
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from game_paths import installation

here = Path(__file__).resolve().parent
app = installation("ww1")
exe = (app / "WW.EXE").read_bytes()
EXE_SHA256 = "d0c051f219e0b5bb8bb351d306ecaed62690e4a17d214d63f04b41c9ad5c7795"
if hashlib.sha256(exe).hexdigest() != EXE_SHA256:
    raise SystemExit(f"{app / 'WW.EXE'} is not WW.EXE 1.2 DX3 (SHA-256 {EXE_SHA256[:8]}…)")

BASE = 0x100000
END = 0x650000
STACK_TOP = 0x1ff000
memory = bytearray(END - BASE)


def put(address, data):
    memory[address - BASE:address - BASE + len(data)] = data


def get(address, size):
    return bytes(memory[address - BASE:address - BASE + size])


MAGIC, FLAGS = 0x1badb002, 0x10000
put(BASE, struct.pack("<8I", MAGIC, FLAGS, (-MAGIC - FLAGS) & 0xffffffff, BASE, BASE, END, END, BASE + 32))

pe = struct.unpack_from("<I", exe, 0x3c)[0]
image_base = struct.unpack_from("<I", exe, pe + 24 + 28)[0]
section_table = pe + 24 + struct.unpack_from("<H", exe, pe + 20)[0]
sections = []
for i in range(struct.unpack_from("<H", exe, pe + 6)[0]):
    name = exe[section_table + 40 * i:section_table + 40 * i + 8].rstrip(b"\0").decode()
    _, rva, size, offset = struct.unpack_from("<IIII", exe, section_table + 40 * i + 8)
    sections.append((name, rva, size, offset))
    if offset:  # .bss has no raw data; the image is already zero there
        put(image_base + rva, exe[offset:offset + size])


def file_offset(rva):
    for _, r, size, offset in sections:
        if offset and r <= rva < r + size:
            return offset + rva - r
    raise ValueError(f"RVA {rva:#x} has no raw data")


def c_string(offset):
    return exe[offset:exe.index(b"\0", offset)].decode("latin1")


imports = {}
descriptor = file_offset(struct.unpack_from("<I", exe, pe + 24 + 104)[0])
while struct.unpack_from("<5I", exe, descriptor)[3]:
    lookup, _, _, _, iat = struct.unpack_from("<5I", exe, descriptor)
    k = 0
    while (entry := struct.unpack_from("<I", exe, file_offset(lookup or iat) + 4 * k)[0]):
        imports[image_base + iat + 4 * k] = (f"#{entry & 0xffff}" if entry & 0x80000000
                                             else c_string(file_offset(entry) + 2))
        k += 1
    descriptor += 20
import_names = [name for _, name in sorted(imports.items())]


def assemble(source):
    """The .text bytes of a position-independent 32-bit AT&T `source`."""
    with tempfile.TemporaryDirectory() as directory:
        obj = Path(directory) / "snippet.o"
        subprocess.run(["clang", "-target", "i386-pc-none-elf", "-c", "-x", "assembler", "-", "-o", obj],
                       input=(".code32\n" + source).encode(), check=True)
        elf = obj.read_bytes()
    sh = struct.unpack_from("<I", elf, 32)[0]
    stride, count = struct.unpack_from("<HH", elf, 46)
    for i in range(count):
        _, kind, attrs, _, offset, size = struct.unpack_from("<6I", elf, sh + stride * i)
        if kind == 1 and attrs & 4:
            return elf[offset:offset + size]
    raise RuntimeError("no .text section")


def jump(address, target):
    """Overwrite the routine at `address` with `jmp target`."""
    put(address, b"\xe9" + struct.pack("<i", target - (address + 5)))


# Import stand-ins (stdcall: the callee pops its arguments). Any other import reports tag 0xf8 and its
# index on port 0xe9 and stops the guest with exit code 5. run(stubs=...) replaces stand-ins for one run.
KNOWN = {
    "GetCurrentThreadId": "movl $1,%eax\nret",
}
import_stub = {}  # name -> stand-in addresses (a name can appear in two descriptors: KERNEL32.dll/.DLL)


def trap(n):
    return bytes([0xb0, 0xf8, 0xe6, 0xe9, 0xb0, n & 0xff, 0xe6, 0xe9]) + bytes.fromhex("b802000000e7f4f4")


for n, (slot, name) in enumerate(sorted(imports.items())):
    import_stub.setdefault(name, []).append(0x200000 + 64 * n)
    put(0x200000 + 64 * n, assemble(KNOWN[name]) if name in KNOWN else trap(n))
    put(slot, struct.pack("<I", 0x200000 + 64 * n))

# Saved by SETUP: the multiboot information pointer (EBX at entry), and the first archive module.
MBI = 0x1ff004
MODULE0 = 0x1ff008

# CRT malloc 0x49a397 (EAX = size, returns EAX, preserves the other registers; verified from the
# wrapper 0x41056c) and free 0x49a486 (EAX = pointer). The stand-in hands out 16-byte aligned blocks
# from the heap SETUP places after the image and any modules (0x2f0ff8 next, 0x2f0ff4 end), and frees
# only the last block (0x2f0ffc). Exhaustion stops the guest with exit code 7.
put(0x2f0000, assemble("""push %ecx
push %edx
mov 0x2f0ff8,%edx
lea 15(%eax),%ecx
and $-16,%ecx
add %edx,%ecx
cmp 0x2f0ff4,%ecx
ja 2f
mov %ecx,0x2f0ff8
mov %edx,0x2f0ffc
mov %edx,%eax
pop %edx
pop %ecx
ret
2: movl $3,%eax
outl %eax,$0xf4
hlt
"""))
put(0x2f0080, assemble("""test %eax,%eax
jz 1f
cmp 0x2f0ffc,%eax
jne 1f
mov %eax,0x2f0ff8
movl $0,0x2f0ffc
1: ret
"""))
jump(0x49a397, 0x2f0000)
jump(0x49a486, 0x2f0080)

# Standard setup:
# - a stack; the multiboot information pointer to MBI and the first module's start to MODULE0;
# - the CRT heap: from 0x700000, or after the last module (QEMU loads modules after the image), to the
#   end of memory (mem_upper);
# - the x87 control word the startup loads (0x49cbc6 -> 0x49e5ea: fninit, then [0x4ba970] = 0x127f:
#   53-bit precision, round to nearest, exceptions masked);
# - the main thread's CRT block made the way the startup makes it (0x49c4c8: 0x49e137(0) allocates and
#   initialises it, RNG state 1 at +0x0c; the result goes to [0x61de10], which the thread-block getter
#   [0x4ba770] = 0x49c4a6 returns).
SETUP = f"""movl ${STACK_TOP},%esp
movl %ebx,{MBI}
movl $0x700000,%edx
movl $0,{MODULE0}
testl $8,(%ebx)
jz 2f
movl 20(%ebx),%ecx
testl %ecx,%ecx
jz 2f
movl 24(%ebx),%esi
movl (%esi),%eax
movl %eax,{MODULE0}
1: movl 4(%esi),%eax
addl $15,%eax
andl $-16,%eax
cmpl %edx,%eax
jb 3f
movl %eax,%edx
3: addl $16,%esi
loop 1b
2: movl %edx,0x2f0ff8
movl 8(%ebx),%eax
shll $10,%eax
addl $0x100000,%eax
movl %eax,0x2f0ff4
fninit
pushl $0x127f
fldcw (%esp)
addl $4,%esp
xorl %eax,%eax
movl $0x49e137,%ecx
call *%ecx
movl %eax,0x61de10
"""


def run(body, setup=True, timeout=120, stubs=None, modules=()):
    """Assemble and run `body` after SETUP; return the bytes the guest wrote to port 0xe9.

    stubs: {import name: AT&T source} stand-ins for this run (stdcall: pop the arguments).
    modules: files QEMU loads as multiboot modules; SETUP stores the first one's address at MODULE0
    (a stub can return it, for example MapViewOfFile). QEMU_MEMORY (MB, default 32) must cover them."""
    source = (SETUP if setup else f"movl ${STACK_TOP},%esp\n") + body + "movl $1,%eax\noutl %eax,$0xf4\nhlt\n"
    code = assemble(source)
    if 32 + len(code) > STACK_TOP - 0x10000 - BASE:
        raise RuntimeError("probe code too large")
    image = bytearray(memory)
    image[32:32 + len(code)] = code
    for name, stub_source in (stubs or {}).items():
        stub = assemble(stub_source)
        if len(stub) > 64:
            raise RuntimeError(f"stand-in for {name} exceeds 64 bytes")
        for address in import_stub[name]:
            image[address - BASE:address - BASE + len(stub)] = stub
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        kernel = work / "probe.multiboot"
        output = work / "result.bin"
        kernel.write_bytes(image)
        command = ["qemu-system-i386", "-accel", "tcg", "-m", os.environ.get("QEMU_MEMORY", "32"),
                   "-kernel", str(kernel), "-display", "none", "-monitor", "none", "-serial", "none",
                   "-no-reboot", "-debugcon", "file:" + str(output),
                   "-device", "isa-debug-exit,iobase=0xf4,iosize=4"]
        if modules:
            if any("," in str(m) for m in modules):
                raise ValueError("QEMU module paths cannot contain commas")
            command += ["-initrd", ",".join(str(m) for m in modules)]
        result = subprocess.run(command, timeout=timeout)
        data = output.read_bytes()
    if result.returncode != 3:
        if len(data) >= 2 and data[-2] == 0xf8:
            raise RuntimeError(f"guest stopped at import {import_names[data[-1]]}")
        if result.returncode == 7:
            raise RuntimeError("guest exhausted the CRT heap stand-in")
        raise RuntimeError(f"guest exit {result.returncode} after {len(data)} bytes (tail {data[-4:].hex()})")
    return data


def archive_stubs(path, print_name=False):
    """Stand-ins for the RES archive open path 0x4107b8 with `path` as the first multiboot module.

    GetFileAttributesA: the file exists; CreateFileA: handle 0x100 (writing the name it is given to port
    0xe9 when print_name, NUL included); GetFileSize: the file's size; CreateFileMappingA: 0x200;
    MapViewOfFile: the module's address (MODULE0). Also sets QEMU_MEMORY to fit the module."""
    size = Path(path).stat().st_size
    os.environ["QEMU_MEMORY"] = str(max(32, (size >> 20) + 64))
    create = ("push %esi\nmov 8(%esp),%esi\n1: lodsb\noutb %al,$0xe9\ntest %al,%al\njnz 1b\npop %esi\n"
              if print_name else "")
    return {
        "GetFileAttributesA": "movl $0x20,%eax\nret $4",
        "CreateFileA": create + "movl $0x100,%eax\nret $28",
        "GetFileSize": f"movl ${size},%eax\nret $8",
        "CreateFileMappingA": "movl $0x200,%eax\nret $24",
        "MapViewOfFile": f"movl {MODULE0},%eax\nret $20",
    }


# One module served as a disk file through the CRT's Win32 calls (fopen/fread/fseek/fclose). The
# routines live at 0x2f1000; the file position is the dword at FILE_POS. The import stand-ins push the
# routine's address and return to it, so the stack arguments stay where the routine expects them.
FILE_POS = 0x2f1ffc


def file_stubs(path, print_name=False):
    """Stand-ins that serve `path` (the first multiboot module) for every CreateFileA.

    CreateFileA: handle 0x100, position 0 (writing the name to port 0xe9, NUL included, when
    print_name); GetFileType: FILE_TYPE_DISK; ReadFile: copies from the module at the position, at most
    to its end; SetFilePointer: FILE_BEGIN/CURRENT/END; CloseHandle: TRUE. Sets QEMU_MEMORY."""
    size = Path(path).stat().st_size
    os.environ["QEMU_MEMORY"] = str(max(32, (size >> 20) + 64))
    routines = {
        "ReadFile": f"""push %esi
push %edi
push %ecx
mov 20(%esp),%edi
mov 24(%esp),%ecx
mov ${size},%eax
sub {FILE_POS},%eax
cmp %eax,%ecx
jbe 1f
mov %eax,%ecx
1: mov {MODULE0},%esi
add {FILE_POS},%esi
add %ecx,{FILE_POS}
mov 28(%esp),%eax
mov %ecx,(%eax)
rep movsb
mov $1,%eax
pop %ecx
pop %edi
pop %esi
ret $20
""",
        "SetFilePointer": f"""mov 16(%esp),%eax
test %eax,%eax
jz 1f
cmp $1,%eax
mov {FILE_POS},%eax
je 2f
mov ${size},%eax
jmp 2f
1: xor %eax,%eax
2: add 8(%esp),%eax
mov %eax,{FILE_POS}
ret $16
""",
        "CreateFileA": ("push %esi\nmov 8(%esp),%esi\n1: lodsb\noutb %al,$0xe9\ntest %al,%al\njnz 1b\npop %esi\n"
                        if print_name else "") + f"movl $0,{FILE_POS}\nmovl $0x100,%eax\nret $28\n",
    }
    stubs = {"GetFileType": "movl $1,%eax\nret $4", "CloseHandle": "movl $1,%eax\nret $4"}
    address = 0x2f1000
    for name, source in routines.items():
        code = assemble(source)
        put(address, code)
        stubs[name] = f"push ${address}\nret"
        address += (len(code) + 15) & ~15
    return stubs
