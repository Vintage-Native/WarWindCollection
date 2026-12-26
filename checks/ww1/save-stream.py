"""Guest CRT and chooser substitutes for native save round trips."""
STUBS = {
    0x4445b0: "mov $1,%eax;ret",
    0x444750: "mov $1,%eax;ret",
    0x49ab5c: """
        pushal
        mov %eax,%edi
        mov 0x388b0c,%esi
        mov %edx,%ecx
        imul %ebx,%ecx
        lea (%esi,%ecx),%eax
        cmp 0x388b08,%eax
        ja 1f
        cld
        rep movsb
        mov %esi,0x388b0c
        popal
        mov %ebx,%eax
        ret
    1:  popal
        xor %eax,%eax
        ret
    """,
    0x49aa70: "mov $0x388b00,%eax;ret",
    0x49ad84: """
        pushal
        mov %eax,%esi
        mov %edx,%ecx
        imul %ebx,%ecx
        mov $0xe9,%dx
        cld
        mov 0x388b08,%edi
        lea (%edi,%ecx),%eax
        cmp 0x388b10,%eax
        ja 1f
        rep movsb
        mov %edi,0x388b08
        popal
        mov %ebx,%eax
        ret
    1:  popal
        xor %eax,%eax
        ret
    """,
    0x49b0a0: "xor %eax,%eax;ret",
}
