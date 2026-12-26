"""Log frame, key and blit arguments for notice probes."""
def install(probe, log):
    for routine, stub, code in [
        (0x4135e4, 0x3e1000, f"""
            movl %eax,{log+4}
            movl %edx,{log+8}
            movl $4,%eax
            ret
        """),
        (0x412e60, 0x3e1100, f"""
            movl %eax,{log+12}
            movl %edx,{log+16}
            ret
        """),
        (0x412fe0, 0x3e1200, f"""
            pushal
            imull $48,{log},%edi
            addl ${log+20},%edi
            stosl
            movl %ebx,%eax
            stosl
            movl 36(%esp),%eax
            stosl
            movl 40(%esp),%eax
            stosl
            movl %edx,%esi
            movl %ecx,%ebx
            movl $4,%ecx
            rep movsl
            movl %ebx,%esi
            movl $4,%ecx
            rep movsl
            incl {log}
            popal
            movl $1,%eax
            ret $8
        """),
    ]:
        probe.put(stub, probe.assemble(code))
        probe.jump(routine, stub)
