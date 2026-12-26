#!/usr/bin/env python3
"""Disassemble WW.EXE's code section BEGTEXT into checks/ww1/WW.disasm.txt.

Watcom wrote every section with VirtualSize 0, so objdump cannot read the PE
directly. This script wraps BEGTEXT's raw bytes in an ELF object with clang
(`.incbin`), disassembles it linearly with objdump at the section's virtual
address (0x410000), and annotates the listing:

- `sub_XXXXXX:` before every direct call target, with its caller count;
- `; Import` after an operand naming an import address table slot, or a
  `jmp [slot]` thunk (`; Import (thunk)`);
- `; "text"` after an operand pointing at a NUL-terminated string in DGROUP;
- `; -> sub_XXXXXX` after a jump into a known call target (a tail call).

Linear disassembly runs through data in code (jump tables, padding); resume
at a confirmed instruction boundary when a listing looks wrong.

Also writes checks/ww1/WW.xrefs.txt: each call target with its callers, each
import with its users, each string with its users.

Usage: python3 -I scripts/ww1/disasm.py [gamedata/WW.EXE]
Needs clang and objdump (LLVM; Xcode's /usr/bin/objdump is LLVM).
"""
import collections
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from game_paths import installation

root = Path(__file__).resolve().parents[2]


def load(path):
    d = path.read_bytes()
    pe = struct.unpack_from("<I", d, 0x3c)[0]
    o = pe + 24
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    optsize = struct.unpack_from("<H", d, pe + 20)[0]
    base = struct.unpack_from("<I", d, o + 28)[0]
    dirs = [struct.unpack_from("<II", d, o + 96 + 8 * i) for i in range(16)]
    sections = {}
    s = o + optsize
    for _ in range(nsec):
        name = d[s:s + 8].rstrip(b"\0").decode("latin1")
        _, va, rsize, roff = struct.unpack_from("<IIII", d, s + 8)
        sections[name] = (base + va, d[roff:roff + rsize] if roff else b"")
        s += 40

    def offset(rva):
        for va, raw in sections.values():
            if va - base <= rva < va - base + len(raw):
                s2 = o + optsize
                for _ in range(nsec):
                    _, sva, rsize, roff = struct.unpack_from("<IIII", d, s2 + 8)
                    if sva <= rva < sva + rsize:
                        return roff + rva - sva
                    s2 += 40
        return None

    def cstr(off):
        return d[off:d.index(b"\0", off)].decode("latin1")

    imports = {}
    i = offset(dirs[1][0])
    while True:
        lookup, _, _, name_rva, iat = struct.unpack_from("<IIIII", d, i)
        if name_rva == 0:
            break
        dll = cstr(offset(name_rva))
        thunks = offset(lookup or iat)
        k = 0
        while (v := struct.unpack_from("<I", d, thunks + 4 * k)[0]):
            imports[base + iat + 4 * k] = f"#{v & 0xffff}" if v & 0x80000000 else cstr(offset(v) + 2)
            k += 1
        i += 20
    return sections, imports, dll


def string_at(sections, address):
    """The printable NUL-terminated string starting at `address` in DGROUP, or None."""
    va, raw = sections["DGROUP"]
    if not va <= address < va + len(raw):
        return None
    i = address - va
    end = raw.find(b"\0", i)
    if end < 0 or end - i < 2 or end - i > 200:
        return None
    text = raw[i:end]
    if any(c < 0x20 and c not in (9, 10, 13) or c > 0x7e for c in text):
        return None
    if i > 0 and 0x20 <= raw[i - 1] <= 0x7e:
        return None  # inside another string
    return text.decode("latin1").encode("unicode_escape").decode()


LINE = re.compile(r"^\s+([0-9a-f]+):\s+((?:[0-9a-f]{2} )+)\s*(.*)$")
IMMEDIATE = re.compile(r"^(?:push|mov)\s.*,?\s*0x([0-9a-f]{6})$|^push\s+0x([0-9a-f]{6})$")


def decode(text_va, text, seeds, tables=()):
    """objdump rows (address, bytes, instruction) of `text`, restarting decoding at each seed address.

    `tables` holds (start, end) ranges of jump tables, listed as `dd` rows instead of instructions."""
    seeds = set(seeds) | {a for t in tables for a in t}
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "text.bin").write_bytes(text)
        cuts = sorted(s - text_va for s in seeds if text_va < s < text_va + len(text))
        parts = ['.section .text,"ax"']
        previous = 0
        for cut in cuts + [len(text)]:
            if cut > previous:
                parts.append(f"L{text_va + previous:x}:")
                parts.append(f'.incbin "text.bin", {previous}, {cut - previous}')
            previous = cut
        (work / "t.s").write_text("\n".join(parts) + "\n")
        subprocess.run(["clang", "-target", "i386-pc-none-elf", "-c", "t.s", "-o", "t.o"], cwd=work, check=True)
        listing = subprocess.run(["objdump", "-d", "-z", f"--adjust-vma={text_va:#x}", "--x86-asm-syntax=intel",
                                  "t.o"], cwd=work, check=True, capture_output=True, text=True).stdout
    rows = []
    for line in listing.splitlines():
        m = LINE.match(line)
        if m:
            rows.append((int(m.group(1), 16), m.group(2).strip(), re.sub(r"\s*<L[0-9a-f]+(\+0x[0-9a-f]+)?>", "",
                                                                          m.group(3))))
    data = {}
    for start, stop in tables:
        for a in range(start, stop, 4):
            raw = text[a - text_va:a - text_va + 4]
            data[a] = (a, " ".join(f"{b:02x}" for b in raw), f"dd\t0x{struct.unpack('<I', raw)[0]:x}")
    rows = [r for r in rows if not any(start <= r[0] < stop for start, stop in tables)] + list(data.values())
    return sorted(rows)


def resync(text_va, text, sections):
    """Decode with restarts at code entries until the set of entries stops growing.

    Seeds: the PE entry, direct call targets, unconditional jump targets (tail calls), jump-table
    entries, code addresses in mov/push immediates and aligned DGROUP dwords that point into BEGTEXT
    (handler tables; values whose low 16 bits are zero are skipped: floats such as 12.0 = 0x41400000).
    A seed must look like a routine start: 4-byte aligned (Watcom pads functions) or right after a
    ret, nop or int3. That keeps targets decoded from data from splitting real instructions.
    Returns the rows and the set of code addresses used as values (address taken)."""
    end = text_va + len(text)

    def plausible(v):
        if not text_va <= v < end:
            return False
        i = v - text_va
        return v % 4 == 0 or text[i - 1] in (0xc3, 0x90, 0xcc) or (text[i - 3] == 0xc2 and text[i - 1] == 0)

    va, raw = sections["DGROUP"]
    taken = set()
    for i in range(0, len(raw) - 3, 4):
        v = struct.unpack_from("<I", raw, i)[0]
        if v & 0xffff and plausible(v):
            taken.add(v)
    seeds = {0x49a6b8} | taken
    tables = set()
    rows = decode(text_va, text, seeds)
    for _ in range(8):
        found = set(seeds)
        found_tables = set(tables)
        for _, _, ins in rows:
            # Jump tables: `jmp dword ptr cs:[4*reg + table]`, or `[reg + table]` with the index scaled
            # beforehand (0x410418); entries run while they point into BEGTEXT.
            m = re.match(r"jmp\s+dword ptr (?:cs:)?\[(?:4\*)?e[a-z]{2} \+ 0x([0-9a-f]+)\]", ins)
            if m and text_va <= (table := int(m.group(1), 16)) < end:
                i = table
                while i + 4 <= end and text_va <= (v := struct.unpack_from("<I", text, i - text_va)[0]) < end:
                    found.add(v)
                    i += 4
                found_tables.add((table, i))
                continue
            m = re.match(r"(?:call|jmp)\s+0x([0-9a-f]+)", ins)
            if m and plausible(v := int(m.group(1), 16)):
                found.add(v)
            m = IMMEDIATE.match(ins)
            if m and plausible(v := int(next(g for g in m.groups() if g), 16)):
                found.add(v)
                taken.add(v)
        if found == seeds and found_tables == tables:
            break
        seeds, tables = found, found_tables
        rows = decode(text_va, text, seeds, sorted(tables))
    return rows, taken


def main():
    exe = Path(sys.argv[1]) if len(sys.argv) > 1 else installation("ww1") / "WW.EXE"
    sections, imports, _ = load(exe)
    text_va, text = sections["BEGTEXT"]
    out_dir = root / "checks/ww1"
    out_dir.mkdir(exist_ok=True)
    rows, taken = resync(text_va, text, sections)
    calls = collections.defaultdict(list)
    for address, _, ins in rows:
        m = re.match(r"call\s+0x([0-9a-f]+)", ins)
        if m:
            calls[int(m.group(1), 16)].append(address)
    entry = 0x49a6b8
    calls.setdefault(entry, [])
    # Import thunks: `jmp dword ptr [slot]`; calls to them are calls to the import.
    thunks = {}
    for address, _, ins in rows:
        m = re.match(r"jmp\s+dword ptr \[0x([0-9a-f]+)\]$", ins)
        if m and int(m.group(1), 16) in imports:
            thunks[address] = imports[int(m.group(1), 16)]
    import_users = collections.defaultdict(list)
    string_users = collections.defaultdict(list)

    lines = []
    for address, raw, ins in rows:
        if address in calls or address in taken:
            lines.append("")
            lines.append(f"sub_{address:06x}:  ; {len(calls.get(address, []))} callers" +
                         ("  (address taken)" if address in taken else "") +
                         ("  (PE entry point)" if address == entry else ""))
        ins = re.sub(r"\s*<\.text(\+0x[0-9a-f]+)?>", "", ins)
        notes = []
        for value in re.findall(r"0x([0-9a-f]{6,8})\b", ins):
            v = int(value, 16)
            if v in imports:
                notes.append(imports[v])
                import_users[imports[v]].append(address)
            elif v in thunks and ins.startswith(("call", "j")):
                notes.append(f"{thunks[v]} (thunk)")
                import_users[thunks[v]].append(address)
            elif (s := string_at(sections, v)) is not None:
                notes.append(f'"{s}"')
                string_users[v].append(address)
            elif ins.startswith("j") and v in calls:
                notes.append(f"-> sub_{v:06x}")
        line = f"  {address:06x}: {raw:<30} {ins}"
        if notes:
            line = f"{line:<88} ; " + "; ".join(notes)
        lines.append(line)
    (out_dir / "WW.disasm.txt").write_text("\n".join(lines) + "\n")

    x = ["# Call targets (address: caller count, callers)"]
    for target in sorted(calls):
        x.append(f"sub_{target:06x}: {len(calls[target])}  " + " ".join(f"{c:06x}" for c in calls[target]))
    x.append("\n# Imports (name: users)")
    for name in sorted(import_users):
        x.append(f"{name}: " + " ".join(f"{c:06x}" for c in import_users[name]))
    x.append("\n# Strings (address \"text\": users)")
    for v in sorted(string_users):
        x.append(f'{v:06x} "{string_at(sections, v)}": ' + " ".join(f"{c:06x}" for c in string_users[v]))
    (out_dir / "WW.xrefs.txt").write_text("\n".join(x) + "\n")
    print(f"{len(rows)} instructions, {len(calls)} call targets, {len(import_users)} imports used, "
          f"{len(string_users)} strings referenced -> checks/ww1/WW.disasm.txt, checks/ww1/WW.xrefs.txt")


if __name__ == "__main__":
    main()
