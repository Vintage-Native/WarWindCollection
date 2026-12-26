"""Collect the two warning dialogs in the fullscreen load probes."""
import struct
import zlib

def install(probe):
    probe.put(0x388f00,probe.assemble("""
        pushal
        mov $0xe9,%dx
        mov 40(%esp),%esi
        mov $96,%ecx
        rep outsb
        mov $0x4c2b2c,%esi
        mov $4,%ecx
        rep outsb
        mov $0x4c2c24,%esi
        mov $1,%ecx
        rep outsb
        mov 0x4c2c04,%esi
        mov 4(%esi),%esi
        mov $307200,%ecx
        rep outsb
        mov 0x4c2b30,%esi
        mov 4(%esi),%esi
        mov $307200,%ecx
        rep outsb
        popal
        mov $6,%eax
        ret $16
    """))
    return "mov $0x388f00,%eax;jmp *%eax"

def check_dialogs(data, restored):
    expected = 0x82ecc096
    for prefix in (b"This is not a valid save game.", b"Save versions do not sync."):
        assert data.startswith(prefix), data[:96]
        assert data[96:101] == struct.pack("<IB", 1, 255), data[96:101]
        assert zlib.crc32(data[101:307301]) == zlib.crc32(data[307301:614501]) == expected
        expected = restored
        data = data[614501:]
    return data
