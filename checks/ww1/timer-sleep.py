"""Stop 410b00 at the start of iteration two and unwind its four saved registers."""


def one_iteration(log):
    return f"""
        cmpl $0,{log}
        jne 1f
        movl 4(%esp),%eax
        movl %eax,{log}
        ret $4
1:      addl $16,%esp
        popl %esi
        popl %edx
        popl %ecx
        popl %ebx
        ret
    """
