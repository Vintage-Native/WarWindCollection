#!/usr/bin/env python3
"""Extract the primary icon from a Win32 PE executable (RT_GROUP_ICON / RT_ICON)
and build a macOS .icns bundle (using crisp nearest-neighbor pixel-art scaling + iconutil).

Usage: python3 scripts/ww2/extract_exe_icon.py <WARWIND2.EXE> <AppIcon.icns>
"""
import os, struct, subprocess, sys, tempfile, zlib
from pathlib import Path


def parse_pe_resources(exe: bytes):
    pe = struct.unpack_from("<I", exe, 0x3C)[0]
    nsec = struct.unpack_from("<H", exe, pe + 6)[0]
    opt = struct.unpack_from("<H", exe, pe + 20)[0]
    rsrc_rva, _ = struct.unpack_from("<II", exe, pe + 24 + 112)
    if rsrc_rva == 0:
        raise RuntimeError("PE has no resource directory")
    secs = []
    for i in range(nsec):
        off = pe + 24 + opt + i * 40
        _, vaddr, rsize, raddr = struct.unpack_from("<4I", exe, off + 8)
        secs.append((vaddr, raddr, rsize))

    def rva2off(rva: int) -> int:
        for v, r, s in secs:
            if v <= rva < v + s:
                return r + (rva - v)
        raise ValueError(f"RVA 0x{rva:x} out of sections")

    rbase = rva2off(rsrc_rva)
    icons = {}
    groups = []

    def walk(off: int, path=()):
        named, ided = struct.unpack_from("<HH", exe, off + 12)
        for i in range(named + ided):
            name, val = struct.unpack_from("<II", exe, off + 16 + 8 * i)
            if val & 0x80000000:
                walk(rbase + (val & 0x7FFFFFFF), path + (name,))
            else:
                drva, dsz = struct.unpack_from("<II", exe, rbase + val)
                data = exe[rva2off(drva):rva2off(drva) + dsz]
                if path and path[0] == 3:
                    icons[path[1]] = data
                elif path and path[0] == 14:
                    groups.append((path[1], data))

    walk(rbase)
    return groups, icons


def decode_dib_icon(dib: bytes):
    """Decode a Win32 RT_ICON DIB (4/8/24/32-bit + 1-bit AND mask) into (w, h, rgba_bytes)."""
    if dib[:8] == b"\x89PNG\r\n\x1a\n":
        raise RuntimeError("PNG-compressed ICO not handled by DIB decoder")
    hdr_sz, w, h2, planes, bpp, comp, _, _, _, clr_used, _ = struct.unpack_from("<IiiHHIIiiII", dib, 0)
    h = abs(h2) // 2
    bottom_up = h2 > 0
    if comp != 0:
        raise RuntimeError(f"Unsupported DIB compression {comp}")

    pal_off = hdr_sz
    pal_count = clr_used if clr_used else (1 << bpp if bpp <= 8 else 0)
    palette = []
    for i in range(pal_count):
        b, g, r, _ = struct.unpack_from("<BBBB", dib, pal_off + 4 * i)
        palette.append((r, g, b))

    xor_off = pal_off + 4 * pal_count
    xor_stride = ((w * bpp + 31) // 32) * 4
    and_off = xor_off + xor_stride * h
    and_stride = ((w + 31) // 32) * 4

    rgba = bytearray(w * h * 4)
    for y in range(h):
        sy = (h - 1 - y) if bottom_up else y
        row_xor = xor_off + sy * xor_stride
        row_and = and_off + sy * and_stride
        for x in range(w):
            and_bit = (dib[row_and + (x >> 3)] >> (7 - (x & 7))) & 1
            if bpp == 4:
                byte = dib[row_xor + (x >> 1)]
                idx = (byte >> 4) if (x & 1) == 0 else (byte & 0xF)
                r, g, b = palette[idx]
                a = 0 if and_bit else 255
            elif bpp == 8:
                r, g, b = palette[dib[row_xor + x]]
                a = 0 if and_bit else 255
            elif bpp == 24:
                b, g, r = dib[row_xor + 3 * x:row_xor + 3 * x + 3]
                a = 0 if and_bit else 255
            elif bpp == 32:
                b, g, r, a = dib[row_xor + 4 * x:row_xor + 4 * x + 4]
                if and_bit and a == 0:
                    a = 0
            else:
                raise RuntimeError(f"Unsupported bpp {bpp}")
            dst = (y * w + x) * 4
            rgba[dst:dst + 4] = bytes((r, g, b, a))
    return w, h, bytes(rgba)


def scale_nearest(w: int, h: int, rgba: bytes, tw: int, th: int) -> bytes:
    out = bytearray(tw * th * 4)
    for y in range(th):
        sy = (y * h) // th
        for x in range(tw):
            sx = (x * w) // tw
            src = (sy * w + sx) * 4
            dst = (y * tw + x) * 4
            out[dst:dst + 4] = rgba[src:src + 4]
    return bytes(out)


def encode_png(w: int, h: int, rgba: bytes) -> bytes:
    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw.extend(rgba[y * w * 4:(y + 1) * w * 4])
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")


def write_icns(path: Path, w: int, h: int, rgba: bytes):
    """Write a standard macOS .icns file with PNG-encoded icon chunks (16..1024 px)."""
    entries = [
        (b"icp4", 16), (b"icp5", 32), (b"icp6", 64),
        (b"ic07", 128), (b"ic08", 256), (b"ic09", 512), (b"ic10", 1024),
    ]
    body = bytearray()
    for ostype, sz in entries:
        png = encode_png(sz, sz, scale_nearest(w, h, rgba, sz, sz))
        body += ostype + struct.pack(">I", 8 + len(png)) + png
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"icns" + struct.pack(">I", 8 + len(body)) + bytes(body))


def main():
    if len(sys.argv) != 3:
        sys.exit("Usage: extract_exe_icon.py <exe_path> <out.icns>")
    exe_path, out_icns = Path(sys.argv[1]), Path(sys.argv[2])
    exe = exe_path.read_bytes()
    groups, icons = parse_pe_resources(exe)
    if not groups:
        sys.exit("No RT_GROUP_ICON found")

    # Pick the highest-resolution / highest-bpp icon from the first group
    _, grp = groups[0]
    _, _, count = struct.unpack_from("<HHH", grp, 0)
    best = None
    for i in range(count):
        w, h, _, _, _, bpp, _, icon_id = struct.unpack_from("<BBBBHHIH", grp, 6 + 14 * i)
        w = w or 256
        h = h or 256
        if icon_id in icons:
            score = (w * h, bpp)
            if best is None or score > best[0]:
                best = (score, icon_id)
    if best is None:
        sys.exit("No matching RT_ICON entries found")

    w, h, rgba = decode_dib_icon(icons[best[1]])
    write_icns(out_icns, w, h, rgba)
    print(f"extracted {w}x{h} icon (id={best[1]}) -> {out_icns}")


if __name__ == "__main__":
    main()
