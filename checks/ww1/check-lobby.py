#!/usr/bin/env python3
"""Replay dialog 107 with persistent controls, installed strings and simulated files."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
dialogs = runpy.run_path(str(here / "check-dialogs.py"))
menu, probe, archive = (dialogs[k] for k in ("menu","probe","archive"))
poke, emit = menu["poke"],menu["emit"]
labels, lists = 0x300000,0x340000
flags, incoming = 0x38f000,0x38e000
separator = b"\xfdWW107\xfa"
regions = [(0x61254c,509),(0x612764,916),(0x612af8,11),(0x61a150,112)]
snapshot = "".join(emit(a,n) for a,n in regions)
length = sum(n for a,n in regions)


def install():
    for number,data in dialogs["dialogs"]():
        if number == 107:
            for ident,_,title,*_ in dialogs["decode"](data)[1]:
                probe.put(labels+ident*256,title.encode()+b"\0")
    probe.put(0x38f100,separator)
    probe.put(0x612510,b"Local\0")
    probe.put(0x612550,struct.pack("<I",1))
    probe.put(0x4b2718,struct.pack("<I",0x38f300))
    probe.put(0x38f300,b"maps\\\0")
    probe.put(0x61a150,bytes([0xa5])*112)
    probe.put(0x41056c,probe.assemble("mov $0x38d000,%eax;ret"))
    stubs = {"GetDlgItem":"mov 8(%esp),%eax;ret $8"}
    position = 0x380000

    def stub(name,code):
        nonlocal position
        blob = probe.assemble(code)
        assert len(blob) < 512
        probe.put(position,blob)
        stubs[name] = f"pushl ${position};ret"
        position += 512

    def trace(tag,words):
        return f"""
            pushal
            mov $0xe9,%dx
            mov ${tag},%al
            out %al,%dx
            lea 36(%esp),%esi
            mov ${4*words},%ecx
            rep outsb
        """

    for name,tag,words in (("EnableWindow",4,2),("SetFocus",5,1),("SetTimer",6,4),
                           ("KillTimer",7,2),("EndDialog",8,2)):
        stub(name,trace(tag,words)+f"popal;mov $1,%eax;ret ${4*words}")
    stub("SetWindowTextA",trace(1,1)+"""
        mov 36(%esp),%edi
        shl $8,%edi
        add $0x300000,%edi
        mov (%esi),%esi
    1:  lodsb
        stosb
        out %al,%dx
        test %al,%al
        jne 1b
        popal
        mov $1,%eax
        ret $8
    """)
    stub("GetWindowTextA",trace(2,1)+"""
        mov 44(%esp),%ecx
        lea 44(%esp),%esi
        xchg %ebx,%ecx
        mov $4,%ecx
        rep outsb
        mov %ebx,%ecx
        dec %ecx
        mov 36(%esp),%esi
        shl $8,%esi
        add $0x300000,%esi
        mov 40(%esp),%edi
        xor %ebx,%ebx
    1:  lodsb
        test %al,%al
        je 2f
        stosb
        inc %ebx
        loop 1b
    2:  movb $0,(%edi)
        mov %ebx,28(%esp)
        popal
        ret $12
    """)
    # One independent count, selection and item-data array per combo.
    stub("SendMessageA",trace(3,3)+"""
        mov 36(%esp),%edi
        shl $7,%edi
        add $0x340000,%edi
        mov 40(%esp),%ebx
        cmp $0x143,%ebx
        jne number
        mov (%esi),%esi
    1:  lodsb
        out %al,%dx
        test %al,%al
        jne 1b
        mov (%edi),%eax
        incl (%edi)
        jmp done
    number:
        mov $4,%ecx
        rep outsb
        mov 44(%esp),%ecx
        xor %eax,%eax
        cmp $0x14b,%ebx
        jne 1f
        mov %eax,(%edi)
        movl $-1,4(%edi)
        jmp done
    1:  cmp $0x151,%ebx
        jne 2f
        mov 48(%esp),%eax
        mov %eax,8(%edi,%ecx,4)
        jmp done
    2:  cmp $0x146,%ebx
        jne 3f
        mov (%edi),%eax
        jmp done
    3:  cmp $0x150,%ebx
        jne 4f
        mov 8(%edi,%ecx,4),%eax
        jmp done
    4:  cmp $0x14e,%ebx
        jne 5f
        mov %ecx,4(%edi)
        jmp done
    5:  cmp $0x147,%ebx
        jne 6f
        mov 4(%edi),%eax
        jmp done
    6:  cmp $0xb8,%ebx
        jne 7f
        mov 0x38f000,%eax
        jmp done
    7:  cmp $0xb9,%ebx
        jne done
        mov %ecx,0x38f000
    done:
        mov %eax,28(%esp)
        popal
        ret $16
    """)
    stub("GetCurrentDirectoryA","mov 8(%esp),%eax;movl $0x413a43,(%eax);mov $3,%eax;ret $8")
    stub("SetCurrentDirectoryA","mov $1,%eax;ret $4")
    stub("FindFirstFileA","""
        mov 8(%esp),%eax
        movl $0x73772e41,44(%eax)
        movw $99,48(%eax)
        movl $65,0x38f004
        mov $42,%eax
        ret $8
    """)
    stub("FindNextFileA","""
        xor %eax,%eax
        cmpl $67,0x38f004
        jge 1f
        incl 0x38f004
        mov 0x38f004,%ecx
        mov 8(%esp),%edx
        mov %cl,44(%edx)
        inc %eax
    1:  ret $8
    """)
    stub("FindClose","mov $1,%eax;ret $4")
    stub("GetPrivateProfileStringA","""
        push %esi
        push %edi
        mov 20(%esp),%esi
        mov 24(%esp),%edi
    1:  lodsb
        stosb
        test %al,%al
        jne 1b
        pop %edi
        pop %esi
        ret $24
    """)
    probe.put(0x38f400,bytes((6,0,3)))
    probe.put(0x38f410,bytes((1,2,3,1,0,1,2,3,4,0,4,2,2,2,4,4)))
    stub("GetPrivateProfileIntA","""
        mov 8(%esp),%ecx
        cmp $0x4b1ba4,%ecx
        jne 1f
        mov 16(%esp),%eax
        movzbl 12(%eax),%eax
        movzbl 0x38f3bf(%eax),%eax
        ret $16
    1:  mov 12(%esp),%eax
        sub $0x4b1ccc,%ecx
        cmp $128,%ecx
        jae 2f
        shr $3,%ecx
        movzbl 0x38f410(%ecx),%eax
    2:  ret $16
    """)
    # Record requests at 0x4868cc. No transport is connected.
    probe.put(0x4868cc,probe.assemble("""
        pushal
        mov $0xe9,%dx
        mov $9,%al
        out %al,%dx
        lea 28(%esp),%esi
        mov $4,%ecx
        rep outsb
        lea 20(%esp),%esi
        mov $8,%ecx
        rep outsb
        mov %ebx,%esi
        mov 24(%esp),%ecx
        rep outsb
        popal
        ret
    """))
    # Script the provider callbacks at slots +0x34 and +0x20. Calls use
    # the original 0x4862ac (five stack words, RET 20), including one
    # participant with flag 0x20 which the original omits.
    probe.put(0x38c000,struct.pack("<I",0x38c100))
    probe.put(0x38c134,struct.pack("<I",0x38c200))
    probe.put(0x38c120,struct.pack("<I",0x38c400))
    probe.put(0x38c800,b"H\0P\0Host\0Guest\0Hidden\0")
    probe.put(0x38c200,probe.assemble("""
        pushal
        mov $0xe9,%dx
        mov $12,%al
        out %al,%dx
        mov 44(%esp),%esi
        push $0
        push $8
        push $0x38c800
        push $0x38c804
        push $77
        call *%esi
        push $0
        push $32
        push $0x38c802
        push $0x38c80f
        push $99
        call *%esi
        cmpl $0,0x38f018
        jne 1f
        push $0
        push $16
        push $0x38c802
        push $0x38c809
        push $88
        call *%esi
        cmpl $3,0x38f00c
        jne 1f
        incl 0x38f018
    1:  popal
        xor %eax,%eax
        ret $20
    """))
    probe.put(0x38c400,probe.assemble("""
        pushal
        mov $0xe9,%dx
        mov $13,%al
        out %al,%dx
        lea 40(%esp),%esi
        mov $4,%ecx
        rep outsb
        incl 0x38f018
        popal
        xor %eax,%eax
        ret $8
    """))
    stub("Sleep",trace(14,1)+"popal;ret $4")
    # Script receipt exactly at the deadline, followed by ten late
    # polls for the first confirmation. Further requests get a reply.
    probe.jump(0x484db0,0x38c500)
    probe.put(0x38c500,probe.assemble("""
        push %edx
        mov $0xe9,%dx
        mov $10,%al
        out %al,%dx
        pop %edx
        mov 0x38f008,%eax
        cmpl $2,0x38f00c
        jne 4f
        cmpl $500,%ebx
        jne 4f
        incl 0x38f014
        cmpl $1,0x38f014
        jne 1f
        addl $500,0x4c29ec
        movb $0x23,0x38e000
        mov $1,%eax
        ret
    1:  cmpl $11,0x38f014
        ja 3f
        addl $1,0x4c29ec
        cmpl $2,0x38f014
        je 2f
        addl $500,0x4c29ec
    2:  xor %eax,%eax
        ret
    3:  movb $0x26,0x38e000
        mov $1,%eax
    4:  ret
    """))
    probe.put(0x41051c,probe.assemble(trace(11,1)+"""
        mov (%esi),%esi
    1:  lodsb
        out %al,%dx
        test %al,%al
        jne 1b
        popal
        ret
    """))
    probe.put(0x484af0,probe.assemble("mov $0x38e000,%eax;ret"))
    return stubs


def run(stubs,case):
    create = int(case not in (0,6))
    # Control zero initializes the dialog. A row of -2 means a button,
    # -1 is an empty selection. 0x113 is a timer (optional incoming code).
    steps = [(0,-2),(199,-2),(207,-2),(200,-2),(300,1),(400,2),(401,2),
             (410,0),(412,0),(410,-1),(1,-2),(0x113,0),(400,-1),
             (300,-1),(200,-2),(300,0),(206,-2),(300,1),(2,-2)]
    if not create:
        steps = [(0,-2),(0x113,0x20),(0x113,0x22),(0x113,0x21),(0x113,0x11),
                 (0x113,0x23),(0x113,0x26),(0x113,0x34),(0x113,0x35),(0x113,0x36),
                 (0x113,0x37),(0x113,0x39),(0x113,0x38)]
    if case >= 2:
        steps = [(0,-2),(300,2),(400,2)]
        if case == 2:
            steps += [(402,3),(8,-2)]
        if case in (3,4):
            steps.append((8,-2))
        if case == 5:
            steps += [(0x113,0x39),(2,-2)]
        if case == 6:
            steps = [(0,-2),(0x113,0x10)]
    body = menu["bind_archive_module"](0,0)+poke(0x61254c,create,4)+poke(flags+12,case,4)
    if case >= 2:
        body += poke(0x612550,0,4)+poke(0x61255c,77,4)+poke(0x4ba490,0x38c000,4)
    for index,(control,row) in enumerate(steps):
        msg = 0x111 if control else 0x110
        word = control
        if control == 0x113:
            msg,word = 0x113,1
            body += poke(flags+8,int(row != 0),4)+poke(incoming,row,1)
            if row in (0x20,0x34):
                body += f"mov ${incoming+1},%edi;mov $400,%ecx;xor %eax,%eax;rep stosb\n"
                body += poke(incoming+32,0x50414d,4)
                for i in range(8):
                    body += poke(incoming+65+42*i,65+i,1)
                    body += poke(incoming+98+42*i,i%4,1)+poke(incoming+99+42*i,4,1)
            elif row in (0x11,0x37):
                for i,player in enumerate((255,0,253,254,255,88,254,255)):
                    body += poke(incoming+1+i*14+9,i%5,1)+poke(incoming+1+i*14+10,player,4)
            elif row in (0x22,0x36,0x21,0x35):
                body += poke(incoming+1,0x434241,4)
            elif row == 0x23:
                body += poke(incoming+1,0,4)+poke(incoming+5,0x216948,4)
            if not row:
                body += poke(flags,1,4)+poke(labels+256*1001,0x676950,4)
        elif row != -2:
            word += 0x10000
            body += poke(lists+128*control+4,row & 0xffffffff,4)
        elif control == 1:
            body += poke(labels+256*1001,0x434241,4)
        body += f"""
            push $0
            push ${word}
            push ${msg}
            push $11
            mov $0x4884c0,%eax
            call *%eax
            mov $0xe9,%dx
            out %al,%dx
        """
        body += snapshot + emit(0x38f100,len(separator))
    data = probe.run(body,stubs=stubs,modules=[archive],timeout=20)
    frames = data.split(separator)
    assert len(frames) == len(steps)+1 and not frames[-1]
    rows = []
    for index,((control,row),frame) in enumerate(zip(steps,frames)):
        assert frame[-length-1] == 0
        calls,state = frame[:-length-1],frame[-length:]
        calls_crc,state_crc = zlib.crc32(calls),zlib.crc32(state)
        rows.append(f"    {{{case}, {control}, {row}, {calls_crc:#010x}, {state_crc:#010x}}},")
    print("PASS dialog 107",case, "create" if create else "join",len(steps),"events")
    return rows


def check():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate",type=Path)
    args = parser.parse_args()
    stubs = install()
    rows = ["// Generated by checks/ww1/check-lobby.py --generate"]
    for case in (1,0,2,3,4,5,6):
        rows.extend(run(stubs,case))
    output = "\n".join(rows)+"\n"
    if args.generate:
        args.generate.write_text(output)
    else:
        assert output == (here.parents[1]/"source/ww1/core/lobby_refs.inc").read_text()


if __name__ == "__main__":
    check()
