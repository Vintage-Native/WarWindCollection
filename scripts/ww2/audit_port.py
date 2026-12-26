#!/usr/bin/env python3
"""Audit WARWIND2.EXE disassembly coverage against the WW2 C++ sources."""
import collections
from pathlib import Path
import re
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from game_paths import PROJECT, installation


def load_pe_sections(exe_path):
    exe = open(exe_path, "rb").read()
    pe_off = struct.unpack_from("<I", exe, 0x3C)[0]
    nsec = struct.unpack_from("<H", exe, pe_off + 6)[0]
    opt_sz = struct.unpack_from("<H", exe, pe_off + 20)[0]
    img_base = struct.unpack_from("<I", exe, pe_off + 52)[0]
    secs = []
    for i in range(nsec):
        so = pe_off + 24 + opt_sz + i * 40
        vsz, va, rsz, ra = struct.unpack_from("<IIII", exe, so + 8)
        secs.append((img_base + va, img_base + va + max(vsz, rsz), ra))
    return exe, secs


def read_cstr(exe, secs, va):
    for s, e, ra in secs:
        if s <= va < e:
            off = ra + (va - s)
            if off < len(exe):
                end = exe.find(b"\x00", off, min(len(exe), off + 64))
                if end > off:
                    bs = exe[off:end]
                    if all(32 <= b < 127 for b in bs) and len(bs) >= 3:
                        return bs.decode("ascii")
    return None


def read_res000_strings(res_path):
    """Read NUL-terminated ASCII strings from DATA/RES.000."""
    try:
        data = open(res_path, "rb").read()
    except OSError:
        return {}
    if len(data) < 8:
        return {}
    count = struct.unpack_from("<I", data, 0)[0]
    offs = [struct.unpack_from("<I", data, 4 + 4 * i)[0] for i in range(count)]
    out = {}
    for i in range(count):
        s = offs[i]
        e = offs[i + 1] if i + 1 < count else len(data)
        if s < e <= len(data):
            raw = data[s:e].split(b"\x00", 1)[0]
            try:
                txt = raw.decode("latin1").replace("\x01", " ").strip()
            except Exception:
                txt = ""
            if txt:
                out[i] = txt[:48]
    return out


def main():
    inspect_mode = "--inspect" in sys.argv
    exe, secs = load_pe_sections(installation("ww2") / "WARWIND2.EXE")
    res0 = read_res000_strings(installation("ww2") / "DATA/RES.000")
    funcs = {}
    order = []
    cur = None
    prev_cc = True
    with open(PROJECT / "checks/ww2/WARWIND2.disasm.txt") as f:
        for lineno, line in enumerate(f, 1):
            m = re.match(r"^\s+([0-9a-f]+):\s+([0-9a-f ]+?)\t(.*)$", line)
            if not m:
                continue
            addr = int(m.group(1), 16)
            ins = m.group(3).strip()
            if ins.startswith("int3"):
                prev_cc = True
                cur = None
                continue
            if prev_cc or cur is None:
                cur = {
                    "addr": addr,
                    "end": addr,
                    "line": lineno,
                    "insns": 0,
                    "callees": set(),
                    "callers": set(),
                    "res": set(),
                    "strs": [],
                }
                funcs[addr] = cur
                order.append(addr)
                prev_cc = False
            cur["end"] = addr
            cur["insns"] += 1
            cm = re.search(r"call\s+0x([0-9a-f]+)", ins)
            if cm:
                cur["callees"].add(int(cm.group(1), 16))
            for rm in re.findall(r"0x800[0-9a-f]{5}", ins):
                cur["res"].add(int(rm, 16))
            for pm in re.findall(r"push\s+0x(4[bc][0-9a-f]{4})", ins):
                s = read_cstr(exe, secs, int(pm, 16))
                if s and len(cur["strs"]) < 4 and s not in cur["strs"]:
                    cur["strs"].append(s)

    for a, info in funcs.items():
        for c in info["callees"]:
            if c in funcs:
                funcs[c]["callers"].add(a)

    cited_core = set()
    cited_sdl = set()
    for subdir, cited in [("core", cited_core), ("sdl3", cited_sdl)]:
        for p in (PROJECT / "source/ww2" / subdir).rglob("*"):
            if p.suffix in (".cpp", ".hpp"):
                for m in re.findall(r"0x4[0-9a-fA-F]{5}", p.read_text()):
                    cited.add(int(m, 16))
    all_cited = cited_core | cited_sdl

    def is_cited(a):
        end = funcs[a]["end"] + 16
        return any(a <= x <= end for x in all_cited)

    game_funcs = [a for a in order if a < 0x4A5000]
    crt_funcs = [a for a in order if a >= 0x4A5000]
    cited_game = [a for a in game_funcs if is_cited(a)]
    print(f"=== BINARY CENSUS ===")
    print(f"Total funcs: {len(order)} | Game (<0x4a5000): {len(game_funcs)} (cited: {len(cited_game)}, uncited: {len(game_funcs)-len(cited_game)}) | CRT: {len(crt_funcs)}")

    if not inspect_mode:
        print("\n=== SUBSYSTEM IDENTIFICATION FOR UNCITED BLOCKS (>= 40 insns) ===")
        for base in range(0x400000, 0x4A6000, 0x2000):
            chunk = [a for a in order if base <= a < base + 0x2000 and not is_cited(a) and funcs[a]["insns"] >= 40]
            if not chunk:
                continue
            strs = []
            ress = set()
            for a in chunk:
                strs.extend(funcs[a]["strs"])
                ress |= funcs[a]["res"]
            strs = list(dict.fromkeys(strs))[:5]
            top_res = [hex(r) for r in sorted(ress)[:4]]
            print(f"0x{base:06x}: {len(chunk):2d} uncited | strs={strs} | res={top_res}")

    print("\n=== REACHABILITY FROM MISSION LOOP + INPUT + HUD (excluding 0x448000..0x44dfff Win32/DDraw & >=0x4a5000 CRT) ===")
    mission_roots = [0x46CCD0, 0x466460, 0x469340, 0x46A9F0, 0x46DD00, 0x470E80, 0x471130, 0x471570,
                     0x472E60, 0x4741E0, 0x477620, 0x487D00, 0x488DE0, 0x43C030, 0x40CCA0, 0x4063D0]
    vis = set()
    q = collections.deque()
    for r in mission_roots:
        if r in funcs:
            q.append(r)
        else:
            cand = [a for a in order if a <= r <= funcs[a]["end"]]
            if cand:
                q.append(cand[0])
    while q:
        x = q.popleft()
        if x in vis:
            continue
        vis.add(x)
        for c in funcs[x]["callees"]:
            if c in funcs and c < 0x4A5000 and c not in vis:
                q.append(c)
    game_reach = sorted(a for a in vis if not (0x448000 <= a < 0x44E000))
    unc_reach = [a for a in game_reach if not is_cited(a)]
    print(f"Reachable non-platform funcs: {len(game_reach)}, Cited: {len(game_reach)-len(unc_reach)}, Uncited: {len(unc_reach)}")
    unc_by_size = sorted(((funcs[a]["insns"], a) for a in unc_reach), reverse=True)
    limit = len(unc_by_size) if inspect_mode else 50
    for ins_n, a in unc_by_size[:limit]:
        if inspect_mode and ins_n < 15:
            continue
        st = funcs[a]["strs"][:2]
        rs = []
        for r in sorted(funcs[a]["res"])[:4]:
            if (r >> 16) == 0x8000 and (r & 0xFFFF) in res0:
                rs.append(f"{hex(r)}='{res0[r & 0xFFFF]}'")
            else:
                rs.append(hex(r))
        callers = [hex(c) for c in sorted(funcs[a]["callers"])[:5]]
        callees = [hex(c) for c in sorted(c for c in funcs[a]["callees"] if c in funcs and c < 0x4A5000)[:5]]
        print(f"  0x{a:06x} ({ins_n:4d}i L{funcs[a]['line']:6d}) from={callers} -> {callees} strs={st} res={rs}")


if __name__ == "__main__":
    main()
