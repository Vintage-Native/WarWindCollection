#!/usr/bin/env python3
"""Pass one installed profile through WW.EXE's 0x486e24 with Win32 profile substitutes."""
import configparser
import runpy
import struct
import zlib
from pathlib import Path

here = Path(__file__).resolve().parent
menu = runpy.run_path(str(here / "check-menu.py"))
probe, emit = menu["probe"], menu["emit"]
table, strings, cursor = 0x340000, 0x350000, 0x38e000
profile = probe.app / "Data" / "NETWORK" / "TAG30.WSC"


def sample():
    probe.put(0x486b34,probe.assemble("movl $0x5c3a43,(%eax);ret"))
    probe.put(0x38d000,profile.name.encode("ascii")+b"\0")
    probe.put(0x612760,struct.pack("<I",0x38d000))
    probe.put(0x612764,bytes([0xa5])*916)
    body = "xor %eax,%eax;mov $0x486e24,%edx;call *%edx\n"+emit(0x612764,916)
    # First measure the section, key and fallback requested at each call.
    record = """
        pushal
        mov $0xe9,%dx
        lea 36(%esp),%esi
        mov $12,%ecx
        rep outsb
        popal
    """
    raw = probe.run(body,stubs={
        "GetPrivateProfileIntA":record+"xor %eax,%eax;ret $16",
        "GetPrivateProfileStringA":record+"xor %eax,%eax;ret $24",
    })
    assert len(raw) == 71*12+916
    config = configparser.ConfigParser(interpolation=None)
    config.read(profile,encoding="latin1")
    name = lambda a: probe.get(a,64).split(b"\0",1)[0].decode("ascii")
    sections = {group.lower():group for group in config}
    values = bytearray()
    text = bytearray()
    for section,key,default in struct.iter_unpack("<3I",raw[:-916]):
        value = config.get(sections[name(section).lower()],name(key),fallback=None)
        if default >= 0x10000:
            values += struct.pack("<I",strings+len(text))
            text += (name(default) if value is None else value).encode("latin1")+b"\0"
        else:
            values += struct.pack("<I",default if value is None else int(value))
    probe.put(table,values)
    probe.put(strings,text)
    probe.put(cursor,struct.pack("<I",table))
    read = f"mov {cursor},%eax;addl $4,{cursor};mov (%eax),%eax\n"
    probe.put(0x38e100,probe.assemble(read+"""
        push %esi
        push %edi
        mov %eax,%esi
        mov 24(%esp),%edi
        mov 28(%esp),%ecx
        dec %ecx
    1:  lodsb
        test %al,%al
        je 2f
        stosb
        loop 1b
    2:  movb $0,(%edi)
        mov %edi,%eax
        sub 24(%esp),%eax
        pop %edi
        pop %esi
        ret $24
    """))
    packed = probe.run(body+emit(cursor,4),stubs={
        "GetPrivateProfileIntA":read+"ret $16",
        "GetPrivateProfileStringA":"push $0x38e100;ret",
    })
    assert len(packed) == 920 and struct.unpack_from("<I",packed,916)[0] == table+len(values)
    assert packed[31:64].split(b"\0",1)[0] == config["General"]["Title"].encode("latin1")[:32]
    return zlib.crc32(packed[:-4])


if __name__ == "__main__":
    result = sample()
    assert result == 0x77f00251, hex(result)
    print("PASS WW.EXE setup profile",profile.name, "71 reads, 916 bytes",hex(result))
