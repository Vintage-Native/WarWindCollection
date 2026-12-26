"""Checkpoint hooks for tracing where a memory value changes in the QEMU probes (diagnostics only).

install(q, sites, cell_addr, original) patches each instruction address in `sites` with a jump to a stub. The
stub compares the dword at `cell_addr` with `original`; the first time it differs it stores the site index + 1
at 0x207300, esi at 0x207304 and the frame counter 0x5c44bc at 0x207308; while the value is unchanged every
site entered stores its index + 1 at 0x20730c (the last one before the change). The displaced whole instructions
run in the stub, so behaviour is unchanged (the sites must not contain relative jumps or calls).
"""
import re
import struct
from pathlib import Path

_disasm = None
def _lengths(address, need=5):
    global _disasm
    if _disasm is None:
        _disasm = {}
        for line in (Path(__file__).resolve().parent / "WARWIND2.disasm.txt").read_text().split("\n"):
            m = re.match(r"\s+([0-9a-f]+):\s+((?:[0-9a-f]{2} )+)\s*\t(.*)", line)
            if m: _disasm[int(m.group(1), 16)] = (len(m.group(2).split()), m.group(3))
    total, a = 0, address
    while total < need:
        n, text = _disasm[a]
        if re.match(r"(call|j[a-z]+)\s", text): raise ValueError(f"site {address:x} displaces {text}")
        total += n; a += n
    return total

def install(q, sites, cell_addr, original):
    q.put(0x207300, b"\0" * 16)
    for k, site in enumerate(sites):
        n = _lengths(site)
        # 0x205100 onward, past the minimap surface at 0x201000-0x204fff and qemu_probe's CRT stubs.
        stub = 0x205100 + 0x60 * k
        record = (bytes.fromhex("833d") + struct.pack("<I", 0x207300) + b"\x00"                 # cmp [0x207300], 0
                  + bytes.fromhex("751c")                                                      # jne done (28 bytes)
                  + bytes.fromhex("c705") + struct.pack("<II", 0x207300, k + 1)
                  + bytes.fromhex("8935") + struct.pack("<I", 0x207304)
                  + bytes.fromhex("50a1") + struct.pack("<I", 0x5c44bc)
                  + bytes.fromhex("a3") + struct.pack("<I", 0x207308) + b"\x58")
        last = bytes.fromhex("c705") + struct.pack("<II", 0x20730c, k + 1)                     # mov [0x20730c], k+1
        code = bytes.fromhex("813d") + struct.pack("<II", cell_addr, original & 0xffffffff)   # cmp [cell], original
        code += bytes([0x75, len(last) + 2]) + last + bytes([0xeb, len(record)]) + record      # jne changed; last; jmp done
        code += q.get(site, n) + b"\xe9" + struct.pack("<i", site + n - (stub + len(code) + n + 5))
        q.put(stub, code)
        q.put(site, b"\xe9" + struct.pack("<i", stub - (site + 5)) + b"\x90" * (n - 5))

def read(data):
    """(first site index + 1 that saw the change, esi there, frame, last site index + 1 entered before it)"""
    return struct.unpack_from("<iiii", data, len(data) - 16)

DUMP = "movl $0x207300,%esi\nmovl $16,%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"
