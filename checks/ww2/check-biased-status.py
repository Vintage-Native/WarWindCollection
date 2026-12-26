"""Static check: the raw biased status flag write at 0x40ace9 is unreachable from WARWIND2.EXE's own code.

0x40ac20 removes status rows (0x716080 + 24 × i: entity +0, kind +0x10) and, for kinds 0 and 2, clears
1 << kind at +0x5a of the row's raw entity ID (0x40ace9). A raw ID of 0x800 or more would address memory past
the 2048-entry table at 0x5c8d60. This script checks, against WARWIND2.disasm.txt and the EXE, that:

1. only the status add 0x40a590 stores rows; the other writers of the count 0x4b7df0 are the table clears
   0x47f620 / 0x485d40 (rep stosd from 0x716080) and the reset at 0x465b70, which adds nothing;
2. no data section holds the address of the table or its count (no save/load table points at it);
3. every call of 0x40a590 whose entity argument is formed by adding 0x800 pushes a constant kind other than 0
   and 2 (kind 0x10 at 0x407711, 0xd at 0x42a937 / 0x43379b / 0x433865, 0x1c–0x1f at 0x488673 / 0x488843 /
   0x488a81 / 0x488c51);
4. every call with kind 0 or 2 pushes an entity that is not formed with 0x800 in the preceding code.

Point 4 is a pattern check over the 30 instructions before each call, not a data-flow proof. Runtime evidence:
QEMU_STATUS_LOG in checks/ww2/qemu_probe.py counts biased adds by kind.
"""
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
from game_paths import installation

here = Path(__file__).resolve().parent
lines = (here / "WARWIND2.disasm.txt").read_text().splitlines()
exe = (installation("ww2") / "WARWIND2.EXE").read_bytes()
row = re.compile(r"\s*([0-9a-f]+):\s+(?:[0-9a-f]{2} )+\s*\t(\S+)\s*(.*?)\s*(?:<.*)?$")
code = []
for line in lines:
    m = row.match(line)
    if m: code.append((int(m.group(1), 16), m.group(2), m.group(3)))

# 1. Writers of the table and the count.
row_writers = sorted({a for a, op, arg in code if op == "mov" and re.match(r"dword ptr \[[^]]*0x7160(8|9)[0-9a-f]\],", arg)})
assert all(0x40a590 <= a < 0x40a620 for a in row_writers), [hex(a) for a in row_writers]
count_writers = sorted(a for a, op, arg in code if op in ("mov", "inc", "dec", "add", "sub") and arg.startswith("dword ptr [0x4b7df0],"))
assert count_writers == [0x40a5f4, 0x40a747, 0x465b7f, 0x47f630, 0x485d50], [hex(a) for a in count_writers]

# 2. No data references.
pe = struct.unpack_from("<I", exe, 60)[0]
table = pe + 24 + struct.unpack_from("<H", exe, pe + 20)[0]
for i in range(struct.unpack_from("<H", exe, pe + 6)[0]):
    name = exe[table + 40 * i:table + 40 * i + 8].rstrip(b"\0")
    size, offset = struct.unpack_from("<II", exe, table + 40 * i + 16)
    if name == b".text": continue
    for value in (0x716080, 0x716098, 0x4b7df0):
        assert struct.pack("<I", value) not in exe[offset:offset + size], (name, hex(value))

# 3 and 4. The calls of 0x40a590.
calls, biased_sites = 0, {}
for k, (a, op, arg) in enumerate(code):
    if op != "call" or arg != "0x40a590": continue
    calls += 1
    # Walk back to the three argument pushes. A nested call's own arguments (popped by `add esp, N` after it)
    # are skipped, so a timer computed by another call (0x43379b) still finds its kind.
    pushes, j, skip = [], k - 1, 0
    while j > k - 40 and len(pushes) < 3 and code[j][1] not in ("ret", "jmp"):
        op_j, arg_j = code[j][1], code[j][2]
        if op_j == "add" and arg_j.startswith("esp, 0x"): skip += int(arg_j[5:], 16) // 4
        elif op_j == "push":
            if skip: skip -= 1
            else: pushes.append(arg_j)
        j -= 1
    entity, kind = pushes[0], pushes[2] if len(pushes) > 2 else None
    window = code[max(0, k - 30):k]
    # Biased: the register pushed as the entity is the destination of an add / lea / or with 0x800.
    biased = any(w[1] in ("add", "lea", "or") and w[2].startswith(entity + ",") and re.search(r"\b0x800\b", w[2])
                 for w in window)
    if biased:
        assert kind is not None and kind.startswith("0x") and kind not in ("0x0", "0x2"), (hex(a), kind)
        biased_sites[a] = kind
    if kind in ("0x0", "0x2"): assert not biased, hex(a)
assert calls == 79, calls
assert biased_sites == {0x407711: "0x10", 0x42a937: "0xd", 0x43379b: "0xd", 0x433865: "0xd", 0x488673: "0x1c",
                        0x488843: "0x1d", 0x488a81: "0x1e", 0x488c51: "0x1f"}, biased_sites
print(f"0x40ace9 unreachable: {len(row_writers)} row writes, all in 0x40a590; {calls} calls checked;",
      "biased adds:", ", ".join(f"{a:#x} kind {k}" for a, k in sorted(biased_sites.items())))
