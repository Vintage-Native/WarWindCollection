#!/usr/bin/env python3
"""Read WW.EXE standard dialog templates and exercise caption replacement."""
from pathlib import Path
import argparse
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
menu = runpy.run_path(str(here / "check-menu.py"))
probe = menu["probe"]
exe = (probe.app / "WW.EXE").read_bytes()
archive = probe.app / "Data/RES.000"


def resource_entries(offset):
    # WW.EXE 1.2 .rsrc directory offsets are relative to the resource base.
    pos = 0xa7000 + (offset & 0x7fffffff)
    count = sum(struct.unpack_from("<HH", exe, pos + 12))
    return dict(struct.iter_unpack("<II", exe[pos+16:pos+16+8*count]))


def resource_data(directory):
    leaf = resource_entries(directory)[0]
    rva, size = struct.unpack_from("<II", exe, 0xa7000 + leaf)
    start = 0xa7000 + rva - 0x240000
    return exe[start:start+size]


def dialogs():
    for number, directory in resource_entries(resource_entries(0)[5]).items():
        yield number, resource_data(directory)


def check_icon_group():
    entries = resource_entries(0)
    icons = resource_entries(entries[3])
    ((name,directory),) = resource_entries(entries[14]).items()
    assert name & 0x80000000
    pos = 0xa7000 + (name & 0x7fffffff)
    size, = struct.unpack_from("<H",exe,pos)
    assert exe[pos+2:pos+2+2*size].decode("utf-16-le") == "WW_ICONS"
    group = resource_data(directory)
    assert struct.unpack_from("<HHH",group) == (0,1,2)
    items = list(struct.iter_unpack("<4BHHIH",group[6:]))
    assert items == [(32,32,16,0,1,4,744,1),(16,16,16,0,1,4,296,2)]
    assert set(icons) == {1,2}
    for *_,length,ident in items:
        assert len(resource_data(icons[ident])) == length
    print("PASS WW_ICONS group and both referenced entries")


def check_bitmap():
    for name,directory in resource_entries(resource_entries(0)[2]).items():
        if not name & 0x80000000:
            continue
        pos = 0xa7000 + (name & 0x7fffffff)
        size, = struct.unpack_from("<H",exe,pos)
        if exe[pos+2:pos+2+2*size].decode("utf-16-le") == "WIZ1":
            data = resource_data(directory)
            assert struct.unpack_from("<IiiHHI",data) == (40,120,225,1,8,0)
            assert len(data) == 0x428 + 120*225 and zlib.crc32(data) == 0x0da57c2c
            print("PASS installed WIZ1 setup bitmap",len(data),hex(zlib.crc32(data)))
            return
    raise AssertionError("Missing WIZ1 resource")


def decode(data):
    pos = 0

    def read(fmt):
        nonlocal pos
        row = struct.unpack_from("<" + fmt, data, pos)
        pos += struct.calcsize("<" + fmt)
        return row

    def field():
        start = pos
        word, = read("H")
        if word == 0xffff:
            return read("H")[0]
        while word:
            word, = read("H")
        return data[start:pos-2].decode("utf-16le")

    style, ex, count, *rect = read("IIH4h")
    header = [style, ex, rect, field(), field(), field()]
    if style & 0x40:
        header.extend([read("H")[0], field()])
    controls = []
    for _ in range(count):
        pos = (pos + 3) & ~3
        flags, extended, x, y, w, h, ident = read("II4hH")
        kind, title = field(), field()
        assert read("H") == (0,)
        controls.append((ident, kind, title, x, y, w, h, flags, extended))
    assert 0 <= len(data)-pos <= 3 and not any(data[pos:])
    return header, controls


def captions(labels):
    # 0x4852f8 passes EAX dialog, EDX child ID. Substitute the child
    # handle with a pointer to the template caption, preserving the CRT
    # conversion and real 0x41094c lookup. Record the resulting pointer
    # relative to the installed archive at SetWindowTextA.
    probe.put(0x388000, b"".join(s.encode()[:9].ljust(10,b"\0") for s in labels))
    stubs = {
        "GetDlgItem": "mov 8(%esp),%eax;ret $8",
        "GetWindowTextA": """
            push %esi
            push %edi
            mov 12(%esp),%esi
            mov 16(%esp),%edi
            mov 20(%esp),%ecx
            rep movsb
            pop %edi
            pop %esi
            mov $1,%eax
            ret $12
        """,
        "SetWindowTextA": """
            mov 8(%esp),%eax
            sub 0x4c2a00,%eax
            push %esi
            push %eax
            mov %esp,%esi
            mov $4,%ecx
            mov $0xe9,%dx
            rep outsb
            pop %eax
            pop %esi
            mov $1,%eax
            ret $8
        """,
    }
    body = menu["bind_archive_module"](0,0)
    for i in range(len(labels)):
        body += f"mov $1,%eax;mov ${0x388000+10*i},%edx;mov $0x484ef8,%esi;call *%esi\n"
    data = probe.run(body, stubs=stubs, modules=[archive])
    check_pages(stubs)
    return [offset for offset, in struct.iter_unpack("<I", data)]


def check_pages(stubs):
    # Handle table indexed by control ID. Each nonzero handle points to
    # the caption returned by GetWindowTextA, including the empty string.
    stubs["GetDlgItem"] = """
        mov 8(%esp),%eax
        mov $0xe9,%dx
        out %al,%dx
        mov %ah,%al
        out %al,%dx
        mov 8(%esp),%eax
        mov 0x389000(,%eax,4),%eax
        ret $8
    """
    stubs["SendMessageA"] = """
        push %esi
        lea 8(%esp),%esi
        mov $16,%ecx
        mov $0xe9,%dx
        rep outsb
        pop %esi
        mov $3,%eax
        cmpl $0x38b100,16(%esp)
        jne 1f
        mov $-1,%eax
    1:  ret $16
    """
    stubs["SetFocus"] = """
        push %esi
        lea 8(%esp),%esi
        mov $4,%ecx
        mov $0xe9,%dx
        rep outsb
        pop %esi
        xor %eax,%eax
        ret $4
    """
    def words(*args):
        return struct.pack("<" + "I"*len(args), *args)

    def child(ident):
        return struct.pack("<H", ident)

    raw = archive.read_bytes()
    callbacks = (0x4852c8,0x48534c,0x4855fc,0x48594c,0x485c1c,0x48600c)
    for page,proc in enumerate(callbacks,100):
        _,controls = decode(dict(dialogs())[page])
        handles = [0]*1020
        titles = {}
        for ident,_,title,*_ in controls:
            handles[ident] = 0x390000 + 16*ident
            probe.put(handles[ident], title.encode().ljust(10,b"\0"))
            titles[ident] = title
        probe.put(0x389000,words(*handles))
        expected = bytearray()
        for ident in range(1000,1020):
            expected += child(ident)
            if titles.get(ident):
                index = 0x22c + int(titles[ident][1:])
                expected += raw[4+4*index:8+4*index]
        if page == 101:
            # First list insertion fails, second succeeds at index 3.
            probe.put(0x4ba494,words(0x38b000))
            probe.put(0x38b000,words(0x38b100,11,0x38b00c,0x38b110,22,0))
            expected += child(304)
            expected += words(handles[304],0x180,0,0x38b100)
            expected += words(handles[304],0x180,0,0x38b110)
            expected += words(handles[304],0x19a,3,22)
        if page == 102:
            expected += child(1005)+child(1004)+child(307)+words(0,0xc5,16,0)
        if page in (103,105):
            ident,limit = (308,32) if page == 103 else (306,20)
            expected += child(ident)+words(handles[ident],0xc5,limit,0)
            expected += child(ident)+words(handles[ident])
        expected.append(int(page in (100,101,104)))
        # HWND, WM_INITDIALOG, WPARAM, LPARAM on stack, callee RET 16.
        init = menu["bind_archive_module"](0,0) + f"""
            push $0
            push $0
            push $0x110
            push $1
            mov ${proc},%eax
            call *%eax
            mov $0xe9,%dx
            out %al,%dx
        """
        if page in (101,102):
            address = 0x61274c if page == 101 else 0x612754
            init += f"mov ${address},%esi;mov $8,%ecx;rep outsb\n"
            expected += words(handles[304],3) if page == 101 else words(handles[1004],handles[1005])
        trace = probe.run(init, stubs=stubs, modules=[archive])
        assert trace == expected, (page,trace.hex(),expected.hex())
        print("PASS page",page,"WM_INITDIALOG",hex(zlib.crc32(trace)))


def check_notifications(setup_crcs=False):
    # Trace Win32 arguments in call order, with no worker or networking.
    def trace(tag, count, result=1):
        return f"""
            push %esi
            mov $0xe9,%dx
            mov ${tag},%al
            out %al,%dx
            lea 8(%esp),%esi
            mov ${4*count},%ecx
            rep outsb
            pop %esi
            mov ${result},%eax
            ret ${4*count}
        """

    stubs = {
        "SetWindowLongA": trace(1,3,0),
        "PostMessageA": trace(2,4),
        "SetFocus": trace(3,1,0),
        "SendMessageA": trace(4,4,7),
        "CreateThread": trace(5,6,42),
        "GetDlgItem": """
            mov 8(%esp),%eax
            mov $0xe9,%dx
            out %al,%dx
            mov %ah,%al
            out %al,%dx
            mov 8(%esp),%eax
            cmp $307,%eax
            je 1f
            cmp $1007,%eax
            jne 2f
        1:  xor %eax,%eax
        2:  ret $8
        """,
        "SetWindowTextA": """
            push %esi
            mov $0xe9,%dx
            lea 8(%esp),%esi
            mov $4,%ecx
            rep outsb
            mov 12(%esp),%esi
        1:  lodsb
            out %al,%dx
            test %al,%al
            jne 1b
            pop %esi
            mov $1,%eax
            ret $8
        """,
    }
    # 0x478970: EAX key, EDX output, EBX capacity, ECX default.
    # 0x478a6c: EAX key, EDX default. Omit local buffer addresses.
    def registers(*offsets):
        return "pushal; mov $0xe9,%dx;" + "".join(
            f"lea {off}(%esp),%esi;mov $4,%ecx;rep outsb;" for off in offsets) + "popal;"
    probe.put(0x478970,probe.assemble(registers(28,16,24)+"movl $0x434241,(%edx);ret"))
    probe.put(0x478a6c,probe.assemble(registers(28,20)+"mov 0x388100,%eax;ret"))
    raw = archive.read_bytes()

    def args(*values):
        return struct.pack("<" + "I"*len(values), *values)

    def event(tag,*values):
        return bytes([tag]) + args(*values)

    def child(ident):
        return struct.pack("<H",ident)

    def reference(page, code, actual):
        if setup_crcs:
            print(f"setup {page} {code} 0x{zlib.crc32(actual):08x}U")

    def run(page, expected, create=0, skip=0, setting=0, result=1,
            next_page=False, selection=0, final_create=None, worker=False,
            notification=None, provider_status=None, provider=None, clear=False,
            thread=None):
        proc = (0x4852c8,0x48534c,0x4855fc,0x48594c,0x485c1c,0x48600c)[page-100]
        probe.put(0x388100,args(setting))
        if notification is None:
            notification = -207 if next_page else -200
        probe.put(0x388110,args(22,0,notification & 0xffffffff))
        probe.put(0x61254c,args(create,skip))
        probe.put(0x6124fc,args(99,42) if worker else args(0,0))
        probe.put(0x61274c,args(304,selection,1004,1005))
        if thread is not None:
            probe.put(0x6124f8,args(0))
            probe.put(0x61250c,args(0))
            probe.put(0x612558,args(0))
            probe.put(0x61274a,b"\xff")
        if provider is not None:
            probe.put(0x4ba490,args(provider))
            probe.put(0x61254c,b"\xa5"*0x1fe)
        body = menu["bind_archive_module"](0,0) + f"""
            push $0x388110
            push $0
            push $0x4e
            push $11
            mov ${proc},%eax
            call *%eax
            mov $0xe9,%dx
            out %al,%dx
        """
        if page == 101:
            body += "mov 0x612750,%eax;out %al,%dx\n"
            expected += bytes([result,7 if notification == -200 else selection & 255])
        else:
            expected += bytes([result])
        if (page == 102 and skip) or final_create is not None:
            body += "mov 0x61254c,%eax;out %al,%dx\n"
            expected += bytes([1 if skip else final_create])
        if provider is not None:
            body += "mov $0x4ba490,%esi;mov $4,%ecx;rep outsb\n"
            body += "mov $0x61254c,%esi;mov $0x1fe,%ecx;rep outsb\n"
            expected += args(0 if clear else provider)
            expected += bytes(0x1fd) + b"\xa5" if clear else b"\xa5"*0x1fe
        if provider_status is not None:
            body += "mov $0x4c2c1c,%esi;mov $4,%ecx;rep outsb\n"
            expected += args(provider_status)
        if thread is not None:
            body += """
                mov $0x6124f8,%esi;mov $12,%ecx;rep outsb
                mov $0x61250c,%esi;mov $4,%ecx;rep outsb
                mov $0x612558,%esi;mov $4,%ecx;rep outsb
                mov $0x61274a,%esi;mov $1,%ecx;rep outsb
            """
            expected += args(303,0,thread,0 if thread else 25,0x484ad0) + b"\0"
        elif worker:
            body += "mov $0x6124fc,%esi;mov $8,%ecx;rep outsb\n"
            expected += args(0,0)
        actual = probe.run(body, stubs=stubs, modules=[archive])
        assert actual == expected, (page,actual.hex(),expected.hex())
        reference(page, notification, actual)

    allow = event(1,11,0,0)
    reject = event(1,11,0,0xffffffff)
    buttons = event(2,22,0x470,0,3)
    run(100,allow+event(2,22,0x470,0,2))
    run(101,buttons+event(3,304)+event(4,304,0x186,0,0)+allow+
        args(0x4b1a84,0)+event(4,304,0x186,2,0)+event(4,304,0x188,0,0),setting=2)
    run(102,reject,skip=1)
    for setting in (0,1,2):
        selected = int(setting == 1)
        text = menu["resource_string"](raw,0x23f-selected)
        run(102,args(0x4b1a9c,16,0x4b1a98)+allow+child(307)+args(0)+b"ABC\0"+buttons+
            args(0x4b1ab0,0)+
            event(4,1005,0xf1,1-selected,0)+event(4,1004,0xf1,selected,0)+
            child(1007)+args(0)+text+b"\0",setting=setting)
    run(103,reject)
    run(103,reject,create=1,skip=1)
    run(103,buttons+args(0x4b1ac4,32,0x4b1a98)+child(308)+args(308)+b"ABC\0",create=1)
    run(104,reject,create=1)
    begin = buttons+child(303)+event(4,303,0x184,0,0)+event(3,303)
    launch = event(5,0,0,0x485050,0,0,0x6124fc)
    run(104,begin+launch,thread=42)
    run(105,event(2,22,0x470,0,5)+args(0x4b1ad8,52,0x4b1a98)+child(306)+args(306)+b"ABC\0")
    stubs["TerminateThread"] = trace(7,2)
    run(104,begin+event(7,42,0)+launch,worker=True,thread=42)
    # 0x485daf passes six words to slot +0x38. The second word points
    # to uninitialized stack storage. Record the remaining arguments.
    probe.put(0x4ba490,args(0x38c000))
    probe.put(0x38c000,args(0x38c100))
    probe.put(0x38c138,args(0x38c700))
    probe.put(0x38c700,probe.assemble(trace(14,6,0).replace(
        "mov $24,%ecx","mov $4,%ecx;rep outsb;add $4,%esi;mov $16,%ecx")))
    stubs["LoadCursorA"] = trace(12,2,19)
    stubs["SetCursor"] = trace(13,1)
    stubs["CreateThread"] = trace(5,6,0)
    run(104,begin+launch+event(12,0,0x7f02)+event(13,19)+
        event(14,0x38c000,5000,0x484f70,303,1)+event(12,0,0x7f00)+event(13,19),thread=0)
    print("PASS 14 setup page activation traces")

    # WM_COMMAND. Use different sender and saved list handles. Capture
    # both lists, both indices and the create flag after every callback.
    def command(page, code, ident, expected, saved_list=304, index=4, games=303, row=5):
        proc = {101:0x48534c,102:0x4855fc,104:0x485c1c}[page]
        probe.put(0x612504,args(22))
        probe.put(0x61254c,args(9))
        probe.put(0x61274c,args(304,4,1004,1005,303))
        probe.put(0x4ba498,args(5))
        body = menu["bind_archive_module"](0,0) + f"""
            push $88
            push ${(code << 16) + ident}
            push $0x111
            push $11
            mov ${proc},%eax
            call *%eax
            mov $0xe9,%dx
            out %al,%dx
            mov $0x61274c,%esi;mov $8,%ecx;rep outsb
            mov $0x61275c,%esi;mov $4,%ecx;rep outsb
            mov $0x4ba498,%esi;mov $4,%ecx;rep outsb
            mov $0x61254c,%esi;mov $4,%ecx;rep outsb
        """
        expected += b"\0" + args(saved_list,index,games,row,9)
        actual = probe.run(body, stubs=stubs, modules=[archive])
        assert actual == expected, (page,code,ident,actual.hex(),expected.hex())
        reference(page, f"command-{code}-{ident}", actual)

    for page in (101,104):
        for code in (0,1,2,3):
            calls = event(4,88,0x188,0,0) if code in (1,2) else b""
            if code == 2:
                calls += event(4,22,0x471,1,0)
            command(page,code,999,calls,88 if page == 101 and code == 1 else 304,
                    7 if page == 101 and calls else 4,88 if page == 104 and calls else 303,
                    7 if page == 104 and calls else 5)
    for ident in (1004,1005):
        selected = int(ident == 1004)
        text = menu["resource_string"](raw,0x23f-selected)
        command(102,0,ident,event(4,1005,0xf1,1-selected,0)+event(4,1004,0xf1,selected,0)+
                child(1007)+args(0)+text+b"\0")
    command(102,1,1004,b"")
    command(102,0,1006,b"")
    print("PASS 12 setup command traces")

    # PSN_WIZNEXT (-207). Capture setting arguments, never access the
    # host registry or start DirectPlay. Preserve the caller's registers.
    settings = probe.assemble("""
        pushal
        mov $0xe9,%dx
        lea 28(%esp),%esi
        mov $4,%ecx
        rep outsb
        lea 20(%esp),%esi
        mov $4,%ecx
        rep outsb
        popal
        ret
    """)
    for at in (0x4789ec,0x4788f0):
        probe.put(at,settings)
    probe.put(0x41051c,probe.assemble("""
        pushal
        mov 40(%esp),%eax
        sub 0x4c2a00,%eax
        push %eax
        push 40(%esp)
        mov %esp,%esi
        mov $8,%ecx
        mov $0xe9,%dx
        rep outsb
        add $8,%esp
        popal
        ret
    """))
    def report(index):
        return args(2) + raw[4+4*index:8+4*index]

    run(101,report(0x243)+reject, next_page=True, selection=0xffffffff)
    query = args(0x4b1a84,2) + event(4,304,0x199,2,0)
    stubs["SendMessageA"] = trace(4,4,0)
    run(101,query+report(0x242)+reject, next_page=True, selection=2)
    stubs["SendMessageA"] = trace(4,4,77)
    for success in (0,1):
        probe.put(0x485194,probe.assemble(f"""
            push %eax
            push %esi
            lea 4(%esp),%esi
            mov $4,%ecx
            mov $0xe9,%dx
            rep outsb
            pop %esi
            pop %eax
            mov ${success},%eax
            ret
        """))
        run(101,query+args(77)+(allow if success else reject), next_page=True, selection=2)
    stubs["GetWindowTextA"] = trace(6,3,0)
    for checked in (0,1,2):
        create = int(checked != 1)
        stubs["SendMessageA"] = trace(4,4,checked)
        expected = child(307)+event(6,0,0x6124c0,16)+args(0x4b1a9c,0x6124c0)
        expected += event(4,1005,0xf0,0,0)+args(0x4b1ab0,create)
        run(102,expected,create=1-create,next_page=True,final_create=create)
    # Game name is a local buffer. Record handle and capacity without
    # depending on the probe's stack address.
    stubs["GetWindowTextA"] = """
        mov 4(%esp),%eax
        mov $0xe9,%dx
        out %al,%dx
        mov 12(%esp),%eax
        out %al,%dx
        mov 8(%esp),%eax
        movb $0,(%eax)
        xor %eax,%eax
        ret $12
    """
    probe.put(0x410540,probe.assemble("""
        pushal
        mov 36(%esp),%eax
        sub 0x4c2a00,%eax
        push %eax
        mov %esp,%esi
        mov $4,%ecx
        mov $0xe9,%dx
        rep outsb
        pop %eax
        popal
        ret
    """))
    run(103,child(308)+bytes([308 & 255,32])+report(0x23c)[4:]+child(308)+
        event(3,308)+reject,next_page=True,final_create=1)
    print("PASS eight setup Next traces")

    # At 0x485b47 and 0x485eba the dialog passes (object, descriptor)
    # on the stack. Capture both without loading a provider.
    probe.put(0x4ba490,args(0x38c000))
    probe.put(0x38c000,args(0x38c100))
    probe.put(0x38c150,args(0x38c200))
    probe.put(0x38c200,probe.assemble("""
        push %esi
        mov $0xe9,%dx
        lea 8(%esp),%esi
        mov $4,%ecx
        rep outsb
        mov 12(%esp),%esi
        mov $124,%ecx
        rep outsb
        pop %esi
        mov 0x388100,%eax
        ret $8
    """))
    probe.put(0x612558,args(0x484ad0))
    probe.put(0x61275c,args(303))
    probe.put(0x612504,args(22))

    def descriptor(mode, item=0):
        data = bytearray(124)
        data[:4] = args(124)
        data[4:20] = probe.get(0x484ad0,16)
        data[20:24] = args(item)
        data[32:36] = args(mode)
        if mode == 2:
            data[24:28] = args(8)
            data[36:40] = b"ABC\0"
        return args(0x38c000) + data

    read_name = child(306)+bytes([306 & 255,52])
    run(105,read_name+report(0x23c)[4:]+child(306)+event(3,306)+reject,
        notification=-208)

    # Record the game name instead of its temporary stack address.
    probe.put(0x4788f0,probe.assemble("""
        pushal
        lea 28(%esp),%esi
        mov $0xe9,%dx
        mov $4,%ecx
        rep outsb
        mov 20(%esp),%esi
        mov $4,%ecx
        rep outsb
        popal
        ret
    """))
    stubs["GetWindowTextA"] = stubs["GetWindowTextA"].replace(
        "movb $0,(%eax)", "movl $0x434241,(%eax)").replace("xor %eax,%eax","mov $3,%eax")
    named = child(308)+bytes([308 & 255,32])+args(0x4b1ac4)+b"ABC\0"+descriptor(2)
    run(103,named+allow,next_page=True,final_create=1)
    run(103,named+args(1)+report(0x244)[4:]+event(4,22,0x471,5,0)+reject,
        next_page=True,setting=1,final_create=1)

    query = child(303)+event(4,303,0x188,0,0)
    stubs["SendMessageA"] = trace(4,4,-1)
    run(104,query+reject,next_page=True)
    # Get selection 3, then return distinct item data for that index.
    stubs["SendMessageA"] = trace(4,4,3).replace("ret $16", """
        cmpl $0x199,8(%esp)
        jne 1f
        mov $77,%eax
    1:  ret $16
    """)
    join = query+event(4,303,0x199,3,0)+descriptor(1,77)
    run(104,join+allow,next_page=True)
    run(104,join+report(0x240)[4:]+reject,next_page=True,setting=0x8877000a)
    run(104,join+args(1)+report(0x245)[4:]+reject,next_page=True,setting=1)
    stubs["TerminateThread"] = trace(7,2)
    run(104,query+event(7,42,0)+event(4,303,0x199,3,0)+descriptor(1,77)+allow,
        next_page=True,worker=True)
    print("PASS seven create and join dialog traces")

    saved = read_name+args(0x4b1ad8)+b"ABC\0"
    run(105,saved+allow,skip=1,notification=-208)
    probe.put(0x38c114,args(0x38c400))
    # The Finish error also passes a third word, 0x410560(status).
    basic_report = probe.get(0x41051c,36)
    probe.put(0x41051c, probe.assemble("""
        pushal
        mov 40(%esp),%eax
        sub 0x4c2a00,%eax
        mov %eax,40(%esp)
        lea 36(%esp),%esi
        mov $12,%ecx
        mov $0xe9,%dx
        rep outsb
        popal
        ret
    """))
    stubs["Sleep"] = trace(9,1)
    for create,status in ((0,0),(1,0),(0,1),(1,0x88770028),(0,0x8877003c)):
        probe.put(0x38c400,probe.assemble(trace(8,5,status)))
        request = event(8,0x38c000,0x61255c,0x612510,
                        0x4b1af0 if create else 0x4b1af4,0x612554)
        if status in (0x88770028,0x8877003c):
            request = (request+event(9,25))*10
        ending = report(0x246)+args(status & 0xffff)+event(4,22,0x471,5,0)+reject if status else allow
        run(105,saved+request+ending,create=create,notification=-208,provider_status=status)
    probe.put(0x388120,args(0x88770028))
    probe.put(0x38c400,probe.assemble(trace(8,5,0).replace("ret $20","xchg %eax,0x388120;ret $20")))
    request = event(8,0x38c000,0x61255c,0x612510,0x4b1af4,0x612554)
    run(105,saved+request+event(9,25)+request+allow,notification=-208,provider_status=0)
    probe.put(0x41051c,basic_report)
    print("PASS eight Finish traces")

    probe.put(0x38c108,args(0x38c500))
    probe.put(0x38c110,args(0x38c600))
    probe.put(0x38c500,probe.assemble(trace(10,1,0)))
    probe.put(0x38c600,probe.assemble(trace(11,1,0)))
    for code in (-206,-209):
        for page in range(100,106):
            for provider in (0,0x38c000):
                clear = page == 102 or (page >= 103 and code == -209)
                close = page == 105 and code == -206
                worker = page == 104 and bool(provider)
                calls = event(7,42,0) if worker else b""
                if provider and (clear or close):
                    calls += event(10 if clear else 11,provider)
                run(page,calls,notification=code,provider=provider,clear=clear,
                    worker=worker,result=int(clear or close or page == 104))
    print("PASS 24 Back and QueryCancel traces")
    if setup_crcs:
        return

    # Dialog 107. Trace helper boundaries and run the original control setup.
    refresh_helper = probe.get(0x487d1c,64)
    for address,tag in ((0x486ba8,12),(0x48635c,13),(0x487d1c,14)):
        probe.put(address,probe.assemble(f"""
            pushal
            mov $0xe9,%dx
            mov ${tag},%al
            out %al,%dx
            popal
            ret
        """))
    stubs["SetTimer"] = trace(15,4)
    probe.put(0x612760,args(0x38d000))
    for i,category in enumerate((6,0,3)):
        probe.put(0x38d000+i*0x126+0x125,bytes([category]))
    probe.put(0x612afc,b"\xa5"*8)
    probe.put(0x61a14b,b"\xa5"*118)
    records = bytearray(b"\xa5"*118)
    for i in range(14,113,14):
        records[i:i+5] = b"\x04"+args(254)
    controls = b"".join(child(i)+event(4,i,0xf1,1,0) for i in range(200,207))
    controls += child(1001)+event(4,1001,0xc5,64,0)
    for create,count in ((0,3),(1,0),(1,3)):
        probe.put(0x612af8,args(count))
        stubs["SendMessageA"] = trace(4,4,5)
        probe.put(0x61254c,args(create))
        expected = controls
        if create:
            expected += event(12)+child(300)+event(4,300,0x14b,0,0)
            for i in range(count):
                expected += child(300)+event(4,300,0x143,0,0x38d104+i*0x126)
                expected += child(300)+event(4,300,0x151,5,i)
        expected += event(15,11,1,100,0)+event(13)+event(14)
        expected += bytes(1)+records+bytes([1])*7+b"\xa5"
        actual = probe.run("""
            push $0
            push $0
            push $0x110
            push $11
            mov $0x4884c0,%eax
            call *%eax
            mov $0xe9,%dx
            out %al,%dx
            mov $0x61a14b,%esi
            mov $118,%ecx
            rep outsb
            mov $0x612afc,%esi
            mov $8,%ecx
            rep outsb
        """,stubs=stubs)
        assert actual == expected, (create,actual.hex(),expected.hex())
    print("PASS dialog 107 initialization in create and join modes")

    def dispatch(message,word,expected,flags=None,slots=None,region=None):
        body = menu["bind_archive_module"](0,0) + f"""
            push $0
            push ${word}
            push ${message}
            push $11
            mov $0x4884c0,%eax
            call *%eax
            mov $0xe9,%dx
            out %al,%dx
        """
        expected += b"\0"
        if flags is not None:
            body += "mov $0x612afc,%esi;mov $7,%ecx;rep outsb\n"
            expected += bytes(flags)
        if slots is not None:
            body += "mov $0x61a159,%esi;mov $112,%ecx;rep outsb\n"
            expected += slots
        if region is not None:
            address,data = region
            body += f"mov ${address},%esi;mov ${len(data)},%ecx;rep outsb\n"
            expected += data
        actual = probe.run(body,stubs=stubs,modules=[archive])
        assert actual == expected, (message,word,actual.hex(),expected.hex())
        return actual

    # Distinct source indices and simulated insertion result.
    for control in (199,200,203,206,207,0x200c8):
        flags = [1]*7
        probe.put(0x612afc,bytes(flags))
        expected = b""
        if 200 <= control <= 206:
            flags[control-200] = 0
            expected = child(300)+event(4,300,0x14b,0,0)
            for i,category in enumerate((6,0,3)):
                if flags[category]:
                    expected += child(300)+event(4,300,0x143,0,0x38d104+i*0x126)
                    expected += child(300)+event(4,300,0x151,5,i)
            expected += event(14)
        dispatch(0x111,control,expected,flags)

    stubs["EndDialog"] = trace(16,2)
    stubs["KillTimer"] = trace(17,2)
    cancel_code = probe.get(0x48772c,64)
    prepare_code = probe.get(0x487778,64)
    probe.put(0x48772c,probe.assemble(trace(18,0)))
    cancel = event(16,11,2)+event(17,11,1)
    dispatch(0x111,2,event(18)+cancel)
    probe.put(0x61255c,args(77))
    probe.put(0x4868cc,probe.assemble("""
        pushal
        mov $0xe9,%dx
        out %al,%dx
        mov %ecx,%eax
        out %al,%dx
        mov %ebx,%esi
        rep outsb
        popal
        ret
    """))
    # Run both callback paths through the original 0x4881a8 before
    # substituting its entry point for the later dispatch-only checks.
    probe.put(0x484af0,probe.assemble("mov $0x38e000,%eax;ret"))
    probe.put(0x484db0,probe.assemble(trace(21,0,1)))
    stubs["SendMessageA"] = trace(4,4,0)
    poll = child(1001)+event(4,1001,0xb8,0,0)
    players = (77,88,99,0x8000004d,88,100,101,102)
    for slot,player in enumerate(players):
        probe.put(0x61a15a+14*slot,args(player))

    def displayed(slot,text):
        return child(420+slot)+args(420+slot)+text+b"\0"

    for sender,slot in ((77,0),(88,1),(0x8000004d,3),(102,7),(103,None)):
        probe.put(0x38e000,b"\x23"+args(sender)+b"remote\0")
        shown = displayed(slot,b"remote") if slot is not None else b""
        dispatch(0x113,1,poll+event(21)+shown)
    chat = child(1001)+event(4,1001,0xb9,0,0)+child(1001)+bytes([233,64])
    chat += bytes([0x23,8])+args(77)+b"ABC\0"
    dispatch(0x111,1,chat+displayed(0,b"ABC")+child(1001)+args(1001)+b"\0")
    stubs["SendMessageA"] = trace(4,4,1)
    probe.put(0x38e000,b"\x23"+args(102)+b"reply\0")
    dispatch(0x113,1,poll+chat+displayed(0,b"ABC")+event(21)+displayed(7,b"reply"))
    print("PASS seven dialog 107 chat display traces")

    probe.put(0x4881a8,probe.assemble(trace(19,0)))
    chat += event(19)
    stubs["SetWindowTextA"] = trace(20,2)
    dispatch(0x111,1,chat+child(1001)+event(20,1001,0x4b1e58))
    probe.put(0x38e000,b"\x38")
    for modified,received in ((0,0),(1,0),(0,1)):
        stubs["SendMessageA"] = trace(4,4,modified)
        probe.put(0x484db0,probe.assemble(trace(21,0,received)))
        dispatch(0x113,1,poll+(chat if modified else b"")+event(21)+(cancel if received else b""))

    # Follow selection and Start through both original send wrappers.
    # Preserve the mode in EDX across 0x487778 as its prologue/exit do.
    probe.put(0x487778,probe.assemble("pushal;"+trace(22,0).replace("ret $0","popal;ret")))
    # The map row is 0 but its item data selects record 2.
    start_gate = probe.get(0x486a9c,64)
    map_send = probe.get(0x4883d8,64)
    probe.put(0x4883d8,probe.assemble(trace(23,0)))
    probe.put(0x486a9c,probe.assemble(trace(28,0)))
    probe.put(0x486b34,probe.assemble("movl $0x5c3a43,(%eax);ret"))
    stubs["SendMessageA"] = trace(4,4,0).replace("ret $16","""
        cmpl $0x150,8(%esp)
        jne 1f
        mov $2,%eax
    1:  ret $16
    """)
    filename = 0x38d000+2*0x126
    probe.put(filename,b"case.ini\0")
    path = b"C:\\network\\case.ini\0"
    def profile_call(n,body):
        return f"""
            pushal
            mov $0xe9,%dx
            lea 36(%esp),%esi
            mov ${4*n},%ecx
            rep outsb
            mov (%esi),%esi
        1:  lodsb
            out %al,%dx
            test %al,%al
            jne 1b
            popal
            {body}
            ret ${4*(n+1)}
        """
    for supplied in (False,True):
        stubs["GetPrivateProfileIntA"] = profile_call(3,
            "mov 8(%esp),%eax" if supplied else "mov 12(%esp),%eax")
        stubs["GetPrivateProfileStringA"] = "mov $0x38f500,%eax; jmp *%eax"
        probe.put(0x38f500,probe.assemble(profile_call(5,f"""
            push %esi
            push %edi
            mov {16 if supplied else 20}(%esp),%esi
            mov 24(%esp),%edi
        2:  lodsb
            stosb
            test %al,%al
            jne 2b
            pop %edi
            pop %esi
        """)))
        data = bytearray(b"\xa5"*916)
        probe.put(0x612764,bytes(data))
        calls = child(300)+event(4,300,0x147,0,0)+child(300)+event(4,300,0x150,0,0)
        for key,offset,width in ((0x4b1ba4,0,1),(0x4b1bb0,1,1),(0x4b1bb8,2,4)):
            calls += args(0x4b1b9c,key,0)+path
            data[offset:offset+width] = args(key if supplied else 0)[:width]
        strings = [(0x4b1bd0,0x4b1bc4,6,25),(0x4b1b94,filename,31,33),
                   (0x4b1bf4,0x4b1bd8,400,256),(0x4b1c1c,0x4b1c00,656,260)]
        strings += [(0x4b1c30+20*i+8*bool(i),0x4b1c24+20*i+8*bool(i),64+42*i,33) for i in range(8)]
        for key,default,offset,size in strings:
            section = 0x4b1c38 if 64 <= offset < 400 else 0x4b1b9c
            calls += args(section,key,default,0x612764+offset,size)+path
            value = probe.get(key if supplied else default,size).split(b"\0")[0]+b"\0"
            data[offset:offset+len(value)] = value
        for section,base,stride,gap,default,offset,width in (
            (0x4b1c38,0x4b1ccc,8,0,3,33,1),(0x4b1c38,0x4b1d0c,8,0,4,34,1),
            (0x4b1d54,0x4b1d4c,8,12,0,35,1),(0x4b1d98,0x4b1d4c,8,12,0,36,2),
            (0x4b1da4,0x4b1d4c,8,12,0,38,2),(0x4b1dbc,0x4b1db0,12,4,0,40,1),
            (0x4b1dbc,0x4b1e14,8,0,0,41,1)):
            for i in range(8):
                key = base+stride*i+(gap if i else 0)
                calls += args(section,key,default)+path
                pos = 64+42*i+offset
                data[pos:pos+width] = args(key if supplied else default)[:width]
        actual = dispatch(0x111,0x10000+300,calls+event(23)+event(14)+event(28),region=(0x612764,data))
        # Drop the two combo messages before the profile reads, then
        # three helper tags and the callback return before the 916 bytes.
        print("  map profile",int(supplied),hex(zlib.crc32(actual[38:-920])),
              hex(zlib.crc32(actual[-916:])))
    probe.put(0x4883d8,map_send)
    print("PASS dialog 107 map profile defaults and supplied values")
    probe.put(0x486e24,probe.assemble(trace(26,0)))
    probe.put(0x486a9c,probe.assemble(trace(28,0)))
    send_registers = """
        pushal
        mov $0xe9,%dx
        lea 16(%esp),%esi
        mov $16,%ecx
        rep outsb
        popal
    """
    probe.put(0x4868cc,probe.assemble(send_registers+"ret"))
    stubs["SendMessageA"] = trace(4,4,0)
    blocks = ((0x34,0x612764,400),(0x36,0x6128f4,256),(0x35,0x6129f4,260))
    updates = b"".join(args(ptr,0,size,code) for code,(_,ptr,size) in zip((0x20,0x22,0x21),blocks))
    dispatch(0x111,0x10000+300,child(300)+event(4,300,0x147,0,0)+
             child(300)+event(4,300,0x150,0,0)+event(26)+updates+event(14)+event(28))
    stubs["SendMessageA"] = trace(4,4,-1)
    dispatch(0x111,0x10000+410,child(410)+event(4,410,0x147,0,0)+
             args(0x61a150,0,112,0x11)+child(300)+event(4,300,0x147,0,0))

    # Script only the receive boundary. The original reads 0x4c29ec.
    probe.put(0x484db0,probe.assemble("""
        pushal
        mov 0x38e800,%esi
        mov $0xe9,%dx
        mov $37,%al
        out %al,%dx
        mov $5,%ecx
        rep outsb
        mov %esi,0x38e800
        mov -5(%esi),%eax
        add %eax,0x4c29ec
        movzbl -1(%esi),%eax
        mov %al,0x38e000
        mov %eax,28(%esp)
        popal
        ret
    """))
    probe.put(0x4c29ec,args(100))
    probe.put(0x612564,b"\x03")
    probe.put(0x61255c,args(77))
    for i,ident in enumerate((77,253,254,255,88,254,255,99)):
        probe.put(0x61a15a+14*i,args(ident))
    for delayed,retries in ((0,0),(0x34,10),(0x10,20)):
        calls = event(17,11,1)+event(22)
        replies = bytearray()
        for code,ptr,size in (*blocks,(0x37,0x61a150,112),(0x10,0,0)):
            for ident in (88,99):
                request = args(ptr,ident,size,code)
                calls += request
                if code == delayed and ident == 88:
                    # A different message exactly at the deadline, then silence.
                    replies += args(500)+b"\x23"
                    calls += event(37,500)+b"\x23"
                    for n in range(retries):
                        delta = 501 if n else 1
                        replies += args(delta)+b"\0"
                        calls += event(37,delta)+b"\0"
                        if n+1 == retries:
                            calls += args(1)+report(0x43f)[4:]
                        calls += request
                replies += args(0)+b"\x26"
                calls += event(37,0)+b"\x26"
        probe.put(0x38e800,args(0x38e900))
        probe.put(0x38e900,bytes(replies)+8*(args(0)+b"\x26"))
        dispatch(0x111,8,calls+event(16,11,8))
    print("PASS three Start acknowledgement traces")
    probe.put(0x484db0,probe.assemble(trace(21,0,1)))

    for failure in (0,0x34,0x36,0x35,0x37,0x10):
        probe.put(0x488278,probe.assemble(send_registers+f"""
            pushal
            mov $0xe9,%dx
            lea 36(%esp),%esi
            mov $4,%ecx
            rep outsb
            popal
            xor %eax,%eax
            cmp ${failure},%edx
            setne %al
            ret $4
        """))
        calls = event(17,11,1)+event(22)
        for code,ptr,size in blocks:
            calls += args(0,code,ptr,11,size)
            if code == failure:
                break
        calls += args(0,0x37,0x61a150,11,112)+args(0,0x10,0,11,0)
        if failure == 0x10:
            calls += report(0x441)[4:]+event(15,11,1,100,0)
        else:
            calls += event(16,11,8)
        dispatch(0x111,8,calls)
    print("PASS eight dialog 107 outgoing update traces")

    # Follow Start through the original assignment scan and timeout branch.
    probe.put(0x487778,prepare_code)
    probe.put(0x48772c,cancel_code)
    probe.put(0x4ba490,args(0x38c000))
    probe.put(0x38c120,args(0x38c700))
    probe.put(0x38c700,probe.assemble(trace(35,2,0)))
    probe.put(0x488278,probe.assemble(trace(36,1,1)))
    probe.put(0x612565,args(77))
    probe.put(0x612565+60,args(88))
    probe.put(0x612565+120,args(99))
    probe.put(0x612564,b"\x03")
    for create in (0,1):
        probe.put(0x61254c,args(create))
        notify = args(0,88,0,0x38)+args(0,99,0,0x38) if create else b""
        dispatch(0x111,2,notify+cancel)

    # Only control 400 has a selection, with item data 77.
    stubs["SendMessageA"] = trace(4,4,-1).replace("ret $16","""
        cmpl $400,4(%esp)
        jne 1f
        xor %eax,%eax
        cmpl $0x150,8(%esp)
        jne 1f
        mov $77,%eax
    1:  ret $16
    """)
    found = child(400)+event(4,400,0x147,0,0)+child(400)+event(4,400,0x150,0,0)
    absent = found+b"".join(child(i)+event(4,i,0x147,0,0) for i in range(401,408))
    finish = b"".join(event(36,n) for n in (400,256,260,112,0))+event(16,11,8)
    for count,shrink in ((0,False),(1,False),(3,True),(2,False)):
        probe.put(0x612564,bytes([count]))
        update = "movb $1,0x612564;" if shrink else ""
        probe.put(0x48635c,probe.assemble(update+trace(13,0)))
        calls = event(17,11,1)
        if count <= 1:
            calls += found*count
        else:
            scan = found+absent+args(0,88,0,0x38)
            if shrink:
                scan += absent+args(0,99,0,0x38)
            calls += (scan+event(13)+event(9,100))*(1 if shrink else 50)
            calls += found
            if not shrink:
                calls += absent+event(35,0x38c000,88)+event(13)
        dispatch(0x111,8,calls+finish)
    print("PASS four Start preparation and two Cancel traces")
    for address,tag in ((0x487778,22),(0x4883d8,23),(0x488484,24)):
        probe.put(address,probe.assemble("pushal;"+trace(tag,0).replace("ret $0","popal;ret")))
    start = event(17,11,1)+event(22)+event(23)+event(24)
    for success in (0,1):
        probe.put(0x488278,probe.assemble("""
            pushal
            mov $0xe9,%dx
            lea 16(%esp),%esi
            mov $16,%ecx
            rep outsb
            popal
        """+trace(25,1,success)))
        end = event(16,11,8) if success else report(0x441)[4:]+event(15,11,1,100,0)
        dispatch(0x111,8,start+args(0,16,0,11)+event(25,0)+end)
    print("PASS dialog 107 filters, cancel, chat, timer and start callbacks")

    # Record EAX at 0x486e24 and EDX at 0x487d1c.
    for address,tag in ((0x486e24,26),(0x487d1c,27)):
        probe.put(address,probe.assemble(f"""
            pushal
            mov $0xe9,%dx
            mov ${tag},%al
            out %al,%dx
            lea {28 if tag == 26 else 20}(%esp),%esi
            mov $4,%ecx
            rep outsb
            popal
            ret
        """))
    choice_helper = probe.get(0x487a88,64)
    player_helper = probe.get(0x4877e0,64)
    for address,tag in ((0x486a9c,28),(0x4877e0,29),(0x487a88,30)):
        probe.put(address,probe.assemble(trace(tag,0)))

    def query(ident):
        return child(ident)+event(4,ident,0x147,0,0)

    item = 0x12345678
    for control in (300,400,407,410,413,417,408,418):
        for selected in (False,True):
            map_selected = not selected if control == 413 else selected
            stubs["SendMessageA"] = trace(4,4,3 if selected else -1).replace("ret $16",f"""
                cmpl $300,4(%esp)
                jne 2f
                mov ${3 if map_selected else -1},%eax
            2:  cmpl $0x150,8(%esp)
                jne 1f
                mov ${item},%eax
            1:  ret $16
            """)
            state = bytearray(b"\xa5"*112)
            probe.put(0x61a159,bytes(state))
            expected = b""
            if control not in (408,418):
                expected = query(control)
                if selected:
                    expected += child(control)+event(4,control,0x150,3,0)
            if control == 300:
                if selected:
                    expected += event(26,item)+event(23)
                expected += event(27,int(selected))+event(28)
            elif 400 <= control <= 407:
                if selected:
                    struct.pack_into("<I",state,14*(control-400)+1,item)
                expected += event(29)+event(28)+event(23)+event(24)
            elif 410 <= control <= 417:
                state[14*(control-410)] = item & 255 if selected else 4
                expected += event(24)+query(300)
                if map_selected:
                    expected += event(30)
            dispatch(0x111,0x10000+control,expected,slots=state)
    print("PASS 16 dialog 107 selection traces")


    # Exercise the real Start gate with row indices distinct from item data.
    probe.put(0x486a9c,start_gate)
    stubs["EnableWindow"] = trace(34,2)
    stubs["SendMessageA"] = trace(4,4,1).replace("ret $16","""
        cmpl $0x147,8(%esp)
        jne 1f
        mov 4(%esp),%eax
        mov 0x38d000(,%eax,4),%eax
    1:  ret $16
    """)
    # Trigger, create, map row, player rows, expected number scanned, enabled.
    cases = (
        (300,0,0,[0]*8,0,0),
        (300,1,-1,[0]*8,0,0),
        (300,1,1,[-1]*8,8,1),
        (300,1,0,[0]*8,8,1),
        (400,1,0,[1]*8,1,0),
        (403,1,2,[0,2,-1,1,0,0,0,0],4,0),
        (407,1,0,[2]*7+[1],8,0),
        (407,1,0,[2]*8,8,1),
        (407,0,0,[2]*8,0,0),
    )
    for control,create,map_row,rows,scanned,enabled in cases:
        probe.put(0x61254c,args(create))
        probe.put(0x38d000+4*300,args(map_row & 0xffffffff))
        probe.put(0x38d000+4*400,args(*(r & 0xffffffff for r in rows)))
        row = map_row if control == 300 else rows[control-400]
        calls = query(control)
        if row != -1:
            calls += child(control)+event(4,control,0x150,row,0)
        if control == 300:
            if row != -1:
                calls += event(26,1)+event(23)
            calls += event(27,int(row != -1))
        else:
            calls += event(29)
        if create:
            calls += query(300)
        calls += b"".join(query(400+i) for i in range(scanned))
        calls += child(8)+event(34,8,enabled)
        if control != 300:
            calls += event(23)+event(24)
        dispatch(0x111,0x10000+control,calls)
    probe.put(0x486a9c,probe.assemble(trace(28,0)))
    print("PASS nine dialog 107 Start enable traces")

    # Timer input is a synthetic message, with no transport or live peers.
    def registers(address,tag):
        probe.put(address,probe.assemble(f"""
            pushal
            mov $0xe9,%dx
            mov ${tag},%al
            out %al,%dx
            lea 16(%esp),%esi
            mov $16,%ecx
            rep outsb
            popal
            ret
        """))

    registers(0x4868cc,31)
    registers(0x4881a8,32)
    probe.put(0x612560,args(91))
    probe.put(0x4877e0,probe.assemble("pushal;"+trace(29,0).replace("ret $0","popal;ret")))
    stubs["SendMessageA"] = trace(4,4,0)
    header = poll+event(21)
    ack = event(31,0,91,0,0x26)
    display = child(1000)+event(20,1000,0x6128f4)
    refresh = event(27,1)+event(29)
    for code,address,size,calls in (
        (0x20,0x612764,400,event(27,1)),
        (0x34,0x612764,400,ack),
        (0x21,0x6129f4,260,b""),
        (0x35,0x6129f4,260,ack),
        (0x22,0x6128f4,256,display),
        (0x36,0x6128f4,256,display+ack),
        (0x11,0x61a150,112,refresh),
        (0x37,0x61a150,112,refresh+ack),
    ):
        payload = bytes((i+code)%251 for i in range(size))
        probe.put(0x38e000,bytes([code])+payload+b"!")
        probe.put(address-1,b"\xff"*(size+2))
        dispatch(0x113,1,header+calls,region=(address-1,b"\xff"+payload+b"\xff"))

    for code,calls in (
        (0x23,event(32,77,0x38e005,0,11)),
        (0x26,b""),
        (0x10,event(13)+ack+event(16,11,8)+event(17,11,1)),
    ):
        probe.put(0x38e000,bytes([code])+args(77)+b"ABC\0")
        dispatch(0x113,1,header+calls)

    probe.put(0x4881f0,probe.assemble(trace(33,0)))
    probe.put(0x38e000,b"\x39")
    for create,row in ((0,0),(1,-1),(1,3)):
        probe.put(0x61254c,args(create))
        stubs["SendMessageA"] = trace(4,4,0).replace("ret $16",f"""
            cmpl $0x147,8(%esp)
            jne 1f
            mov ${row},%eax
        1:  ret $16
        """)
        calls = event(13)+event(29)
        if create:
            calls += event(28)+query(300)+(event(23) if row != -1 else b"")+event(24)
        dispatch(0x113,1,header+calls+event(33))
    print("PASS 14 dialog 107 incoming message traces")

    # Re-enter the real player-list helper through both callback paths.
    probe.put(0x4877e0,player_helper)
    probe.put(0x41094c,b"\xc3")  # Keep string keys visible in CB_ADDSTRING.
    stubs["EnableWindow"] = trace(34,2)
    probe.put(0x612564,b"\0")
    probe.put(0x61255c,args(77))
    for create,row,local,mask in ((0,3,77,0),(1,3,77,0),(0,-1,77,0),
                                  (0,3,88,0),(0,3,77,1),(0,3,253,2)):
        probe.put(0x61254c,args(create))
        for i in range(8):
            probe.put(0x6127c5+42*i,bytes([mask if i == 7 else 0]))
        state = bytearray(112)
        struct.pack_into("<I",state,108,local)
        probe.put(0x38e000,b"\x11"+state)
        stubs["SendMessageA"] = trace(4,4,0).replace(
            "ret $16","mov $0x38f000,%edx; jmp *%edx")
        probe.put(0x38f000,probe.assemble(f"""
            cmpl $0x147,8(%esp)
            jne 1f
            mov ${row},%eax
        1:  cmpl $0x146,8(%esp)
            jne 2f
            mov ${2+int(mask==2)},%eax
        2:  cmpl $0x150,8(%esp)
            jne 3f
            mov $255,%eax
            sub 12(%esp),%eax
        3:  ret $16
        """))
        calls = header+event(27,1)
        if mask:
            calls += child(407)+event(4,407,0x14b,0,0)
            count = 2+int(mask==2)
            for i in range(count):
                calls += child(407)+event(4,407,0x143,0,0x8000025b+i)
                calls += child(407)+event(4,407,0x151,0,255-i)
            calls += child(407)+event(4,407,0x146,0,0)
            for i in range(count):
                calls += event(4,407,0x150,i,0)
            calls += child(407)+event(4,407,0x14e,count-1,0)
            if mask == 1:
                struct.pack_into("<I",state,108,254)
        enabled = int(local == 77 and not mask and row != -1)
        calls += query(300)+child(1001)+event(34,1001,enabled)
        if enabled and not create:
            calls += child(1001)+event(3,1001)
        dispatch(0x113,1,calls,region=(0x61a150,state))

    probe.put(0x6127c5+42*7,b"\0")
    probe.put(0x61254c,args(0))
    stubs["SendMessageA"] = trace(4,4,3).replace("ret $16","""
        cmpl $0x150,8(%esp)
        jne 1f
        mov $77,%eax
    1:  ret $16
    """)
    state = bytearray(112)
    probe.put(0x61a150,bytes(state))
    struct.pack_into("<I",state,108,77)
    calls = query(407)+child(407)+event(4,407,0x150,3,0)
    calls += query(300)+child(1001)+event(34,1001,1)+child(1001)+event(3,1001)
    dispatch(0x111,0x10000+407,calls+event(28)+event(23)+event(24),region=(0x61a150,state))
    print("PASS seven dialog 107 player control traces")

    # Rebuild combo 403. Controls 400 and 407 already have selected IDs.
    # Keep actual CB_SETITEMDATA values for the original 0x486944 search.
    probe.put(0x612564,b"\x03")
    for i,ident in enumerate((77,0x8000004d,99)):
        probe.put(0x612565+60*i,args(ident)+b"Name\0")
    probe.put(0x38f100,args(0))
    stubs["SendMessageA"] = trace(4,4,0).replace(
        "ret $16","mov $0x38f000,%edx; jmp *%edx")
    probe.put(0x38f000,probe.assemble("""
        mov 8(%esp),%ecx
        cmp $0x147,%ecx
        jne 1f
        cmpl $300,4(%esp)
        je 9f
        cmpl $400,4(%esp)
        je 9f
        cmpl $407,4(%esp)
        je 9f
        mov $-1,%eax
        jmp 9f
    1:  cmp $0x150,%ecx
        jne 2f
        mov $77,%eax
        cmpl $400,4(%esp)
        je 9f
        mov $99,%eax
        cmpl $407,4(%esp)
        je 9f
        mov 12(%esp),%ecx
        mov 0x38f104(,%ecx,4),%eax
        jmp 9f
    2:  cmp $0x151,%ecx
        jne 3f
        mov 12(%esp),%ecx
        mov 16(%esp),%eax
        mov %eax,0x38f104(,%ecx,4)
        jmp 9f
    3:  cmp $0x146,%ecx
        je 4f
        cmp $0x143,%ecx
        jne 9f
        mov 0x38f100,%eax
        incl 0x38f100
        jmp 9f
    4:  mov 0x38f100,%eax
    9:  ret $16
    """))
    def combo(message,w=0,l=0):
        return child(403)+event(4,403,message,w,l)

    for mask in (1,2,3):
        probe.put(0x6127c5+42*3,bytes([mask]))
        state = bytearray(112)
        struct.pack_into("<I",state,52,0x8000004d)
        probe.put(0x38e000,b"\x11"+state)
        calls = header+event(27,1)+combo(0x14b)
        count = 3 if mask & 2 else 2
        for i in range(count):
            calls += combo(0x143,0,0x8000025b+i)+combo(0x151,i,255-i)
        if mask & 1:
            first = query(400)+child(400)+event(4,400,0x150,0,0)
            scan = first+b"".join(query(i) for i in range(401,408))
            scan += child(407)+event(4,407,0x150,0,0)
            calls += first+scan+combo(0x143,0,0x612569+60)+combo(0x151,count,0x8000004d)+scan
            count += 1
        else:
            struct.pack_into("<I",state,52,254)
        calls += combo(0x146)+b"".join(event(4,403,0x150,i,0) for i in range(count))
        calls += combo(0x14e,count-1 if mask & 1 else 1)
        calls += query(300)+child(1001)+event(34,1001,0)
        dispatch(0x113,1,calls,region=(0x61a150,state))
    print("PASS three populated dialog 107 player list traces")

    probe.put(0x487d1c,refresh_helper)
    probe.put(0x484ef8,probe.assemble("""
        pushal
        mov %edx,%eax
        mov $0xe9,%dx
        out %al,%dx
        mov %ah,%al
        out %al,%dx
        popal
        ret
    """))
    def enable(control,value=0):
        return child(control)+event(34,control,value)

    def send(control,message,w=0,l=0):
        return child(control)+event(4,control,message,w,l)

    title = event(20,11,0x8000022d)
    probe.put(0x612af8,args(0))
    for create in (0,1):
        probe.put(0x61254c,args(create))
        stubs["SendMessageA"] = trace(4,4,-1)
        reset = title+b"".join(child(i) for i in (1010,1011,1012,1013,8,2,1000))
        for i in range(8):
            reset += child(430+i)+send(410+i,0x14b)+enable(410+i)+enable(400+i)
        reset += b"".join(child(i) for i in range(200,207))
        if create:
            reset += child(1000)
        else:
            reset += child(1000)+event(20,1000,0x4b1e54)+enable(300)
            reset += b"".join(enable(i) for i in range(200,207))
            reset += b"".join(enable(410+i)+enable(400+i) for i in range(8))
        reset += enable(1001)
        init = controls+(event(12)+send(300,0x14b) if create else b"")
        dispatch(0x110,0,init+event(15,11,1,100,0)+event(13)+reset)
        dispatch(0x111,0x10000+300,query(300)+reset+event(28))

    probe.put(0x487a88,probe.assemble("pushal;"+trace(30,0).replace("ret $0","popal;ret")))
    probe.put(0x4877e0,probe.assemble(trace(29,0)))
    stubs["SendMessageA"] = trace(4,4,0)
    for create in (0,1):
        probe.put(0x61254c,args(create))
        state = bytearray(b"\xa5"*112)
        probe.put(0x61a150,state)
        calls = query(300)+send(300,0x150)+event(26,0)+event(23)+title
        if not create:
            calls += send(300,0x14b)+send(300,0x143,0,0x612783)+send(300,0x14e)
        calls += child(1000)+event(20,1000,0x6128f4)+event(30)
        for i in range(8):
            control = 400+i
            probe.put(0x6127c5+42*i,bytes([i%2]))
            calls += child(430+i)+event(20,430+i,0x6127a4+42*i)
            calls += enable(control,create)+send(control,0x14b)
            if i%2 == 0:
                calls += send(control,0x143,0,0x8000025b)+send(control,0x151,0,255)
                calls += send(control,0x14e)+enable(control)
                struct.pack_into("<I",state,10+14*i,255)
        dispatch(0x111,0x10000+300,calls+event(29)+event(28),region=(0x61a150,state))
    print("PASS six dialog 107 refresh traces")

    probe.put(0x487a88,choice_helper)
    # Store each rebuilt combo's item data until the next reset.
    stubs["SendMessageA"] = trace(4,4,0).replace(
        "ret $16","mov $0x38f000,%edx; jmp *%edx")
    probe.put(0x38f000,probe.assemble("""
        mov 8(%esp),%ecx
        cmp $0x14b,%ecx
        jne 1f
        movl $0,0x38f100
        jmp 9f
    1:  cmp $0x143,%ecx
        jne 2f
        mov 0x38f100,%eax
        incl 0x38f100
        jmp 9f
    2:  cmp $0x151,%ecx
        jne 3f
        mov 12(%esp),%ecx
        mov 16(%esp),%eax
        mov %eax,0x38f104(,%ecx,4)
        jmp 9f
    3:  cmp $0x146,%ecx
        jne 4f
        mov 0x38f100,%eax
        jmp 9f
    4:  cmp $0x150,%ecx
        jne 9f
        mov 12(%esp),%ecx
        mov 0x38f104(,%ecx,4),%eax
    9:  ret $16
    """))
    # The first two assignments fill option 0. A third falls back to 4.
    # The last active row starts with an item absent from its list.
    for create,control in ((1,410),(0,417)):
        state = bytearray(112)
        probe.put(0x61254c,args(create))
        probe.put(0x38f104,args(0))
        for i,(fixed,old) in enumerate(zip((4,0,4,2,2,2,None,4),(4,1,0,3,3,3,1,9))):
            probe.put(0x6127c5+42*i,bytes([int(fixed is not None),fixed or 0]))
            state[9+14*i] = old
        probe.put(0x61a150,bytes(state))
        calls = query(control)+send(control,0x150)+event(24)+query(300)
        values = (0,0,4,2,2,4,1,4) if create else (4,0,0,2,2,4,1,4)
        for i,value in enumerate(values):
            ident = 410+i
            state[9+14*i] = value
            calls += enable(ident,create)+send(ident,0x14b)
            if i in (0,2,7):
                choices = [0,1,3,4] if value == 0 else [1,3,4]
                for row,choice in enumerate(choices):
                    key = 0x8000022f if choice == 4 else 0x800001a5+choice
                    calls += send(ident,0x143,0,key)+send(ident,0x151,row,choice)
                row = choices.index(value)
                # Slot 7 retains invalid 9 only when the command targets slot 0.
                for _ in range(2 if i == 7 and control == 410 else 1):
                    calls += child(ident)+event(4,ident,0x146,0,0)
                    calls += b"".join(event(4,ident,0x150,j,0) for j in range(row+1))
                calls += send(ident,0x14e,row)
            else:
                if i != 6:
                    key = 0x8000022f if value == 4 else 0x800001a5+value
                    calls += send(ident,0x143,0,key)+send(ident,0x14e)
                calls += enable(ident)
        dispatch(0x111,0x10000+control,calls,region=(0x61a150,state))
    print("PASS dialog 107 option limits and fallback")


def check_map_files():
    # Original create-mode initialization, with a synthetic directory and files.
    def dword(value):
        return struct.pack("<I",value)

    def text_arg(offset):
        return f"""
            push %esi
            mov {offset+4}(%esp),%esi
            mov $0xe9,%dx
        1:  lodsb
            out %al,%dx
            test %al,%al
            jne 1b
            pop %esi
        """

    def mark(tag,result):
        return probe.assemble(f"""
            pushal
            mov $0xe9,%dx
            mov ${tag},%al
            out %al,%dx
            lea 28(%esp),%esi
            mov $4,%ecx
            rep outsb
            popal
            mov ${result},%eax
            ret
        """)

    restore = {a:probe.get(a,64) for a in (0x49a486,0x41056c,0x48635c,0x487d1c)}
    probe.put(0x49a486,mark(1,0))
    probe.put(0x41056c,mark(2,0x38d000))
    probe.put(0x48635c,b"\xc3")
    probe.put(0x487d1c,b"\xc3")
    probe.put(0x61254c,dword(1))
    probe.put(0x4b2718,dword(0x38e000))
    probe.put(0x38e000,b"maps\\\0")
    probe.put(0x612af8,dword(9))
    probe.put(0x38d000,b"\xa5"*588)
    stubs = {
        "GetDlgItem":"mov 8(%esp),%eax;ret $8",
        "SendMessageA":"xor %eax,%eax;ret $16",
        "SetTimer":"mov $1,%eax;ret $16",
        "GetCurrentDirectoryA":"""
            mov 8(%esp),%eax
            movl $0x413a43,(%eax)
            cmpb $0,0x38e110
            jne 1f
            incb 0x38e110
            movb $90,2(%eax)
        1:
            mov $3,%eax
            ret $8
        """,
        "SetCurrentDirectoryA":text_arg(4)+"mov $1,%eax;ret $4",
        "FindNextFileA":"""
            xor %eax,%eax
            cmpl $0,0x38e100
            jne 1f
            incl 0x38e100
            mov 8(%esp),%edx
            movb $66,44(%edx)
            inc %eax
        1:  ret $8
        """,
        "FindClose":"mov $0xe9,%dx;mov 4(%esp),%eax;out %al,%dx;ret $4",
        "GetPrivateProfileStringA":text_arg(24)+"""
            mov 12(%esp),%edx
            mov 16(%esp),%eax
            mov (%edx),%edx
            mov %edx,(%eax)
            movw $99,4(%eax)
            mov $5,%eax
            ret $24
        """,
        "GetPrivateProfileIntA":text_arg(16)+"""
            mov 16(%esp),%eax
            movzbl 12(%eax),%eax
            sub $65,%eax
            ret $16
        """,
    }
    pattern = b"maps\\network\\*.wsc\0"
    for populated,padding in ((False,0xa5),(True,0xa5),(True,0)):
        # Exercise both untouched sentinels and the real 0x41056c zero fill.
        probe.put(0x38d000,bytes([padding])*588)
        probe.put(0x38e110,b"\0")
        probe.put(0x612760,dword(0x38c000 if populated else 0))
        stubs["FindFirstFileA"] = text_arg(4)+("""
            movl $0,0x38e100
            mov 8(%esp),%eax
            movl $0x73772e41,44(%eax)
            movw $99,48(%eax)
            mov $42,%eax
            ret $8
        """ if populated else "mov $-1,%eax;ret $8")
        expected = pattern
        records = bytearray([padding])*588
        if populated:
            expected = b"\1"+dword(0x38c000)+pattern+b"*maps\\\0C:Z\0\2"+dword(588)+pattern
            for i,name in enumerate((b"A.wsc\0",b"B.wsc\0")):
                expected += (b"C:A\\network\\"+name)*2
                pos = i*294
                records[pos:pos+6] = name
                records[pos+260:pos+266] = name
                records[pos+293] = i
            expected += b"*"
        expected += dword(0x38d000 if populated else 0)+dword(2 if populated else 0)+records
        actual = probe.run("""
            push $0
            push $0
            push $0x110
            push $11
            mov $0x4884c0,%eax
            call *%eax
            mov $0xe9,%dx
            mov $0x612760,%esi
            mov $4,%ecx
            rep outsb
            mov $0x612af8,%esi
            mov $4,%ecx
            rep outsb
            mov $0x38d000,%esi
            mov $588,%ecx
            rep outsb
        """,stubs=stubs)
        assert actual == expected, (populated,actual,expected)
        if not populated or not padding:
            # Host allocators use different addresses. Match the file
            # requests and table bytes independently of the address.
            operations = actual[:-596]
            if populated:
                operations = operations[5:].replace(b"\2"+dword(588),b"")
            print("  map search",int(populated),hex(zlib.crc32(operations)),
                  hex(zlib.crc32(actual[-592:])))
    for address,data in restore.items():
        probe.put(address,data)
    print("PASS empty and populated map enumeration")


def check_dialog_return():
    def words(*values):
        return struct.pack("<"+"I"*len(values),*values)

    def record(tag,count,result,pop):
        return f"""
            pushal
            mov $0xe9,%dx
            mov ${tag},%al
            out %al,%dx
            lea 36(%esp),%esi
            mov ${4*count},%ecx
            rep outsb
            popal
            mov ${result},%eax
            ret ${pop}
        """

    saved = {a:probe.get(a,64) for a in (0x49a486,0x41094c,0x41051c)}
    probe.put(0x49a486,probe.assemble("""
        pushal
        mov $0xe9,%dx
        lea 28(%esp),%esi
        mov $4,%ecx
        rep outsb
        popal
        ret
    """))
    probe.put(0x41094c,b"\xc3")
    probe.put(0x41051c,probe.assemble(record(3,3,0,0)))
    probe.put(0x4c2c20,words(11))
    probe.put(0x4ba490,words(0x38c000))
    probe.put(0x38c000,words(0x38c100))
    probe.put(0x38c128,words(0x38c700))
    probe.put(0x38c700,probe.assemble(record(2,2,0,8)))
    probe.put(0x61255c,words(77))
    probe.put(0x4b342c,b"\xa5")
    for create,result,local in ((0,8,0),(1,2,0),(1,-1,0),(1,8,0),(1,8,7),(1,8,None)):
        probe.put(0x61254c,words(create))
        table = 0x38d000 if create and result != -1 else 0
        probe.put(0x612760,words(table))
        probe.put(0x612af8,words(3))
        slots = bytearray(b"\xa5"*112)
        ids = [88,253,255,254,0x8000004d,99,0,101]
        if local is not None:
            ids[local] = 77
        for i,ident in enumerate(ids):
            struct.pack_into("<I",slots,14*i+10,ident)
        probe.put(0x61a150,bytes(slots))
        expected = b"\1"+words(0,107,11,0x4884c0,0,table)
        index = 0xa5
        if create and result == 8:
            expected += b"\2"+words(0x38c000,0)+b"\3"+words(1,0x8000043e,3)
            if local is not None:
                index = local+1
            for i,ident in enumerate(ids):
                kind = {253:1,254:2,255:2,77:8}.get(ident,16)
                struct.pack_into("<BI",slots,14*i,kind,0xffffffff if kind <= 2 else ident)
        expected += b"\4"+words(0,result & 0xffffffff,0,0)+bytes([index])+slots
        actual = probe.run("""
            mov $0x488b7c,%eax
            call *%eax
            push %eax
            mov $0xe9,%dx
            mov %esp,%esi
            mov $4,%ecx
            rep outsb
            pop %eax
            mov $0x612760,%esi
            mov $4,%ecx
            rep outsb
            mov $0x612af8,%esi
            mov $4,%ecx
            rep outsb
            mov 0x4b342c,%al
            out %al,%dx
            mov $0x61a150,%esi
            mov $112,%ecx
            rep outsb
        """,stubs={"DialogBoxParamA":record(1,5,result,20),"SetCursor":record(4,1,0,4)})
        assert actual == expected, (create,result,local,actual.hex(),expected.hex())
        print("  lobby return",create,result,local,hex(zlib.crc32(actual[-125:])))
    # Run the outer setup routine with an already initialized provider list.
    # The sheet stand-in sets only the state consumed after its return.
    saved[0x410274] = probe.get(0x410274,64)
    probe.put(0x410274,b"\xc3")
    probe.put(0x4ba494,words(1))
    probe.put(0x4ba490,words(0))
    probe.put(0x38c120,words(0x38c800))
    probe.put(0x38c110,words(0x38c900))
    probe.put(0x38c108,words(0x38ca00))
    for tag,address,n in ((5,0x38c800,2),(6,0x38c900,1),(7,0x38ca00,1)):
        probe.put(address,probe.assemble(record(tag,n,0,4*n)))
    probe.put(0x612760,words(0x38d400))
    probe.put(0x612508,words(0x38d000))
    probe.put(0x6124bc,words(0x38d100))
    probe.put(0x38d100,words(0,0,0x38d300,0x38d200))
    probe.put(0x38d200,words(0,0,0,0))
    for provider,bypass,count,result in (
            (0,0,3,2),(0,1,3,2),(1,0,0,2),(1,0,3,2),(1,0,3,8),(1,0,3,-1)):
        ptr = 0x38c000 if provider else 0
        sheet = f"""
            movl ${ptr},0x4ba490
            movl ${bypass},0x612550
            movl $77,0x61255c
            movb ${count},0x612564
            xor %eax,%eax
            ret $4
        """
        expected = b""
        opened = provider or bypass
        if opened:
            expected += b"\1"+words(0,107,11,0x4884c0,0,0x38d400)+b"\4"+words(0)
        cancelled = opened and result == 2
        if cancelled:
            if provider:
                if count:
                    expected += b"\5"+words(ptr,77)
                expected += b"\6"+words(ptr)+b"\7"+words(ptr)
            expected += words(0x38d000,0x38d300,0x38d100,0x38d200)
        keep = opened and not cancelled
        expected += words(int(keep),ptr if keep else 0,0 if cancelled else 0x38d000,
                          0 if cancelled else 0x38d100)+bytes([count if keep else 0])
        actual = probe.run("""
            mov $0x486464,%eax
            call *%eax
            push %eax
            mov $0xe9,%dx
            mov %esp,%esi
            mov $4,%ecx
            rep outsb
            pop %eax
            mov $0x4ba490,%esi
            mov $4,%ecx
            rep outsb
            mov $0x612508,%esi
            mov $4,%ecx
            rep outsb
            mov $0x6124bc,%esi
            mov $4,%ecx
            rep outsb
            mov 0x612564,%al
            out %al,%dx
        """,stubs={"FindResourceA":"xor %eax,%eax;ret $12",
                    "PropertySheetA":sheet,"DialogBoxParamA":record(1,5,result,20),
                    "SetCursor":record(4,1,0,4)})
        assert actual == expected, (provider,bypass,count,result,actual.hex(),expected.hex())
        print("  setup return",provider,bypass,count,result,hex(zlib.crc32(actual[-17:])))
    print("PASS six setup caller and Cancel cleanup traces")
    for a,data in saved.items():
        probe.put(a,data)
    print("PASS six dialog 107 return and slot conversion traces")


def check_first_setup():
    def words(*values):
        return struct.pack("<"+"I"*len(values),*values)

    def trace(tag,n,result=1):
        return f"""
            pushal
            mov $0xe9,%dx
            mov ${tag},%al
            out %al,%dx
            lea 36(%esp),%esi
            mov ${4*n},%ecx
            rep outsb
            popal
            mov ${result},%eax
            ret ${4*n}
        """

    def event(tag,*values):
        return bytes([tag])+words(*values)

    def allocate(counter,stride):
        return probe.assemble(f"""
            pushal
            mov $0xe9,%dx
            lea 28(%esp),%esi
            mov $4,%ecx
            rep outsb
            popal
            mov {counter},%eax
            addl ${stride},{counter}
            ret
        """)

    probe.put(0x410274,b"\xc3")
    probe.put(0x41056c,allocate(0x38c000,1024))
    probe.put(0x49a397,allocate(0x38c004,128))
    probe.put(0x49a486,b"\xc3")
    probe.put(0x38c000,words(0x390000,0x394000))
    probe.put(0x4ba490,words(0,0))
    probe.put(0x4c2c20,words(11))
    palette = bytes(i%251 for i in range(944))
    probe.put(0x4c2168,palette)
    label = menu["resource_string"](archive.read_bytes(),0x23a)+b"\0"
    for count in (0,2):
        enum = ""
        expected = event(1,0x48512c,0)
        nodes = []
        names = (b"Alpha\0",b"Beta\0")[:count]+(label,)
        for i,name in enumerate(names):
            guid = 0x38c100+16*i if i<count else 0x484ae0
            if i<count:
                probe.put(0x38c200+16*i,name)
                enum += f"""
                    push $0
                    push $0
                    push $1
                    push ${0x38c200+16*i}
                    push ${guid}
                    call *24(%esp)
                    mov $0xe9,%dx
                    out %al,%dx
                """
            expected += words(12,len(name))+(b"\1" if i<count else b"")
            nodes.append(words(0x394000+128*i,guid,0x390000+1024*(i-1) if i else 0)+name)
        probe.put(0x38c400,probe.assemble(enum+"xor %eax,%eax;ret $8"))
        stubs = {
            "DirectPlayEnumerate":trace(1,2).replace("ret $8","mov $0x38c400,%eax;jmp *%eax"),
            "FindResourceA":trace(2,3,42 if count else 0),
            "CreatePalette":trace(3,1,43),"LoadResource":trace(4,2,44),
            "LockResource":trace(5,1,0x398000),"GetDC":trace(6,1,45),
            "SelectPalette":trace(7,3),"RealizePalette":trace(8,1),
            "CreateDIBitmap":trace(9,6,46),"ReleaseDC":trace(10,2),
            "DeleteObject":trace(11,1),"FreeResource":trace(12,1),
            # The header and six 40-byte pages all have flags at +4
            # and the icon union at +16. Header +32 points to the pages.
            "PropertySheetA":"""
                pushal
                mov $0xe9,%dx
                mov $13,%al
                out %al,%dx
                mov 36(%esp),%ebx
                mov 32(%ebx),%edi
                mov $7,%ebp
            1:  lea 4(%ebx),%esi
                mov $4,%ecx
                rep outsb
                lea 16(%ebx),%esi
                mov $4,%ecx
                rep outsb
                mov %edi,%ebx
                add $40,%edi
                dec %ebp
                jne 1b
                popal
                mov $1,%eax
                ret $4
            """,
        }
        body = f"mov %ebx,{probe.MBI}\n"+menu["bind_archive_module"](0,0)
        for attempt in range(2):
            body += """
                mov $0x486464,%eax
                call *%eax
                mov $0xe9,%dx
                out %al,%dx
                mov 0x4ba494,%esi
            1:  push %esi
                mov $12,%ecx
                rep outsb
                pop %esi
                push %esi
                mov (%esi),%esi
            2:  lodsb
                out %al,%dx
                test %al,%al
                jne 2b
                pop %esi
                mov 8(%esi),%esi
                test %esi,%esi
                jne 1b
            """
            expected += event(2,0,0x4b1af8,2)
            if count:
                ptr = 0x390000+1024*(count+1+attempt)
                expected += words(948)+event(3,ptr)+event(4,0,42)+event(5,44)+event(6,11)
                expected += event(7,45,43,0)+event(8,45)+event(9,45,0x398000,4,0x398428,0x398000,0)
                expected += event(10,11,45)+event(11,43)+event(12,44)
                body += f"mov ${ptr},%esi;mov $948,%ecx;rep outsb\n"
            expected += event(13,0x28,0)+words(8,0)*6
            expected += (event(11,46) if count else b"")+b"\0"+b"".join(reversed(nodes))
            if count:
                expected += struct.pack("<HH",768,236)+palette
        actual = probe.run(body,setup=False,stubs=stubs,modules=[archive])
        assert actual == expected,(count,actual[:150].hex(),expected[:150].hex())
        if count:
            print("  setup palette",hex(zlib.crc32(actual[-948:])))
    print("PASS first setup and reopen with empty and populated provider lists")


def layout_crc(header,controls):
    # Compare decoded fields independently of PE offsets and alignment padding.
    values = []
    def field(value):
        if isinstance(value,int):
            values.append(0x80000000 | value)
        else:
            units = value.encode("utf-16le")
            values.append(len(units)//2)
            values.extend(n for n, in struct.iter_unpack("<H",units))
    values.extend(header[:2])
    values.extend(header[2])
    for value in header[3:6]:
        field(value)
    if len(header) == 8:
        values.append(header[6])
        field(header[7])
    for ident,kind,title,*rest in controls:
        values.append(ident)
        field(kind)
        field(title)
        values.extend(rest)
    return zlib.crc32(b"".join(struct.pack("<I",v & 0xffffffff) for v in values))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--list", action="store_true", help="show decoded controls in dialog units")
    parser.add_argument("--setup-crcs", action="store_true", help="trace setup callbacks and print CRCs")
    args = parser.parse_args()
    if args.setup_crcs:
        check_notifications(setup_crcs=True)
        return
    expected = {100:0x02454916,101:0x4b756079,102:0x6ffd0fda,103:0x472c6556,
                104:0xa96370d0,105:0x58bde44a,107:0x2e044862}
    labels = []
    total = 0
    for number,data in dialogs():
        header,controls = decode(data)
        assert zlib.crc32(repr((header,controls)).encode()) == expected.pop(number), number
        for ident,kind,title,*_,style,extended in controls:
            assert isinstance(title,str), (number,ident)
            assert not (kind==0x82 and style&31==3), (number,ident)  # SS_ICON
            assert not (kind==0x80 and style&0x40), (number,ident)  # BS_ICON
        total += len(controls)
        labels.extend(c[2] for c in controls if c[2])
        if args.list:
            print(number,header,hex(layout_crc(header,controls)))
            for control in controls:
                print("  ",control)
    assert not expected and total == 68
    print("PASS seven dialog layouts, 68 controls")
    check_icon_group()
    check_bitmap()
    raw = archive.read_bytes()
    offsets = [struct.unpack_from("<I",raw,4+4*(0x22c+int(s[1:])))[0] for s in labels]
    original = bytes(probe.memory)
    # GetWindowTextA allows nine bytes plus the terminating NUL.
    edge = ["#","#n","# +5z","#-1","#\t12","#000000014","literal",""]
    for delta in (0,0,5,-1,12,1):
        offsets.append(struct.unpack_from("<I",raw,4+4*(0x22c+delta))[0])
    actual = captions(labels + edge)
    assert actual == offsets, (actual,offsets)
    resolved = b"".join(struct.pack("<I",at)+raw[at:raw.index(b"\0",at)+1] for at in actual)
    print("PASS original caption helper",len(labels),"references and eight edge cases",
          hex(zlib.crc32(resolved)))
    # A helper replaced in one scenario may be the subject of the next.
    for check in (check_map_files,check_notifications,check_dialog_return,check_first_setup):
        probe.memory[:] = original
        check()
    probe.memory[:] = original


if __name__ == "__main__":
    main()
