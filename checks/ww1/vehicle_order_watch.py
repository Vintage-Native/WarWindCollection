"""Original WW.EXE vehicle order writes, including stores between timer samples."""
import struct


def install(probe):
    # In the multiboot guest, identity-map memory with large pages except
    # 4..8 MiB. Split that page so CR0.WP can protect both pages containing
    # the 100 vehicles. Use scratch space after the probe's CRT stand-ins.
    # Keep the multiboot flat code and data selectors for interrupt returns.
    watch = """
        cli
        xor %eax,%eax
        mov %cs,%ax
        movl $0xffff,0x2f4000(%eax)
        movl $0xcf9a00,0x2f4004(%eax)
        movl $0xffff,0x2f4010
        movl $0xcf9200,0x2f4014
        movw $255,0x2f4200
        movl $0x2f4000,0x2f4202
        lgdt 0x2f4200
        mov %ax,0x2f410a
        movw $0x4300,0x2f4108
        movl $0x2f8e00,0x2f410c
        mov %ax,0x2f4172
        movw $0x4400,0x2f4170
        movl $0x2f8e00,0x2f4174
        movw $127,0x2f4206
        movl $0x2f4100,0x2f4208
        lidt 0x2f4206
        mov $0x2f2000,%edi
        mov $0x83,%eax
        mov $1024,%ecx
    1:  stosl
        add $0x400000,%eax
        loop 1b
        movl $0x2f3003,0x2f2004
        mov $0x400003,%eax
        mov $1024,%ecx
    2:  stosl
        add $4096,%eax
        loop 2b
        andb $0xfd,0x2f33a4
        andb $0xfd,0x2f33a8
        mov %cr4,%eax
        or $16,%eax
        mov %eax,%cr4
        mov $0x2f2000,%eax
        mov %eax,%cr3
        mov %cr0,%eax
        or $0x80010000,%eax
        mov %eax,%cr0
    """
    # Save the faulting PC and destination. Retry once with TF set.
    fault = probe.assemble("""
        add $4,%esp
        orl $256,8(%esp)
        push %eax
        mov 4(%esp),%eax
        mov %eax,0x2f4210
        mov %cr2,%eax
        mov %eax,0x2f4214
        orb $2,0x2f33a4
        orb $2,0x2f33a8
        invlpg (0x4e9000)
        invlpg (0x4ea000)
        pop %eax
        iret
    """)
    # Reprotect both pages after the instruction. Include starts at +29..31
    # so an unaligned dword straddling the order cannot escape the log.
    handler = probe.assemble("""
        andl $-257,8(%esp)
        pushal
        andb $0xfd,0x2f33a4
        andb $0xfd,0x2f33a8
        invlpg (0x4e9000)
        invlpg (0x4ea000)
        mov 0x2f4214,%eax
        sub $0x4e9800,%eax
        cmp $4000,%eax
        jae 1f
        xor %edx,%edx
        mov $40,%ecx
        div %ecx
        cmp $29,%edx
        jb 1f
        cmp $35,%edx
        ja 1f
        imul $40,%eax,%eax
        pushl 0x4e9820(%eax)
        pushl 0x2f4214
        pushl 0x2f4210
        pushl 0x542530
        mov %esp,%esi
        mov $16,%ecx
        mov $0xe9,%dx
        rep outsb
        add $16,%esp
    1:  popal
        iret
    """)
    probe.put(0x2f4300, handler)
    probe.put(0x2f4400, fault)
    return watch


def report(data, step, pixels):
    assert struct.unpack_from("<II", data, len(data)-8) == (step, pixels)
    rows = list(struct.iter_unpack("<4I", data[:-8]))
    for timer, pc, dest, value in rows:
        print(f"{timer} {pc:#x} {dest:#x} {value}")
    print(f"{len(rows)} stores through timer {step}")
    return rows
