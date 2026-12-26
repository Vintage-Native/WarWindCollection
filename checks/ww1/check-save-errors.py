#!/usr/bin/env python3
"""WW.EXE 0x444a24 through the original report and MessageBoxA decision."""
import struct
from pathlib import Path
import runpy

probe = runpy.run_path(str(Path(__file__).with_name("qemu_probe.py")))
put, assemble, run = (probe[k] for k in ("put", "assemble", "run"))

# Start with no display and no log stream. Keep the original formatter
# and error dispatcher. Stop at the CRT exit boundary after 0x4863d8.
put(0x49a35e,assemble("xor %eax,%eax;ret"))
put(0x49a37f,assemble("mov $0xe9,%dx;mov $1,%al;out %al,%dx;mov $1,%eax;out %eax,$0xf4;hlt"))
# Keep Watcom fread 0x49ab5c. Supply a binary stream with all available
# bytes already buffered. Stub stream locks and return EOF on refill.
put(0x388080, assemble("ret"))
put(0x4ba774, struct.pack("<II", 0x388080, 0x388080))
put(0x49ce2d, assemble("xor %eax,%eax;ret"))
box = """
    pushal
    mov $0xe9,%dx
    mov 40(%esp),%esi
    mov $128,%ecx
    rep outsb
    mov 44(%esp),%esi
    mov $32,%ecx
    rep outsb
    lea 48(%esp),%esi
    mov $4,%ecx
    rep outsb
    popal
    mov 0x388020,%eax
    ret $16
"""
def capture(header, answer, entry="mov $0x444a24,%esi", snapshots=None, destination=0x388200):
    put(0x388000, struct.pack("<6I", 0x388100, len(header), 0x388100, 0x41, 0, 1))
    put(0x388020, struct.pack("<I", answer))
    put(destination, bytes([0xa5]) * 8)
    dialog = box
    if snapshots is not None:
        dialog = box.replace("popal", f"mov ${destination},%esi;mov $8,%ecx;rep outsb;popal")
    put(0x388100,header)
    data = run(f"""
        mov $0x388000,%eax
        {entry}
        call *%esi
        mov $0xe9,%dx
        xor %eax,%eax
        out %al,%dx
    """, stubs={"MessageBoxA":dialog})
    if snapshots is not None:
        assert len(data) % 172 == 1
        rows = list(struct.iter_unpack("<164s8s", data[:-1]))
        snapshots.extend(row[1] for row in rows)
        data = b"".join(row[0] for row in rows) + data[-1:]
    assert len(data)%164 == 1
    return [(text.split(b"\0")[0],caption.split(b"\0")[0],style)
            for text,caption,style in struct.iter_unpack("<128s32sI",data[:-1])], data[-1]

valid = b"WARSAV" + struct.pack("<I", 1)
bad_tag = (b"This is not a valid save game.\n\nContinue game?", b"Warning message", 0x44)
bad_version = (b"Save versions do not sync.  Game may not operate properly.\n\nContinue game?",
               b"Warning message", 0x44)
for answer in (6, 7):
    assert capture(valid, answer) == ([], 0)
    for header, warnings in [(b"BADHDR" + valid[6:], [bad_tag]),
                             (b"WARSAV" + struct.pack("<I", 2), [bad_version]),
                             (b"BADHDR" + struct.pack("<I", 2), [bad_tag, bad_version])]:
        expected = warnings if answer == 6 else warnings[:1]
        assert capture(header, answer) == (expected, int(answer == 7))
# check-short-header.py covers No with the real caller's preceding cleanup.
for header, number in [(b"", b"00"), (b"WARSAV", b"01")]:
    error = (b"Could not read save info (" + number + b")\n\nAbort game?", b"An ERROR has occurred", 0x14)
    assert capture(header, 6) == ([error], 1)
print("PASS WW.EXE save header decisions")

# 0x444bd4 uses EAX stream, EDX destination, EBX stride, ECX capacity
# and a stack label (RET 4). Suppress the two per-item pump calls.
for address in (0x4157a4, 0x484db0):
    put(address, assemble("ret"))
record = """
    push $0x4b0a8c
    mov $0x388200,%edx
    mov $4,%ebx
    mov $2,%ecx
    mov $0x444bd4,%esi
"""
def words(*values):
    return struct.pack("<" + "I" * len(values), *values)

assert capture(words(4, 2, 0, 0), 6, record) == ([], 0)
for payload, message in [
    (b"", b"could not read base set array info (00)"),
    (words(5), b"base set array size too large (00)"),
    (words(4), b"could not read base set array info (01)"),
    (words(4, 3), b"base set array size too large (01)"),
    (words(4, 2), b"Could not read base set array (02\t0)"),
    (words(4, 2, 0), b"Could not read base set array (02\t4)"),
]:
    error = (message + b"\n\nAbort game?", b"An ERROR has occurred", 0x14)
    result = capture(payload, 6, record)
    assert result == ([error], 1), result

# A missing first item followed by No advances by the destination stride.
errors, exited = capture(words(2, 2), 7, record)
assert not exited and [row[0].split(b"\n")[0] for row in errors] == [
    b"Could not read base set array (02\t0)",
    b"Could not read base set array (02\t4)",
], errors

# Start at the actual base set caller. Seven bytes succeed before EOF.
error = (b"Could not read base set array (02\t7)\n\nAbort game?",
         b"An ERROR has occurred", 0x14)
assert capture(words(1, 8) + bytes(7), 6, "mov $0x444dbc,%esi") == ([error], 1)
print("PASS WW.EXE save record decisions")

# Inspect the destination at MessageBoxA, before the player answers.
for n in range(1, 4):
    prefix = bytes(range(1, n + 1))
    for answer in (6, 7):
        snapshots = []
        errors, exited = capture(words(4, 2) + prefix, answer, record, snapshots)
        assert exited == (answer == 6)
        assert snapshots == [prefix + bytes([0xa5]) * (8 - n)] * (1 if exited else 2), snapshots
        assert [row[0] for row in errors] == [
            b"Could not read base set array (02\t%d)\n\nAbort game?" % offset
            for offset in ([0] if exited else [0, 4])
        ]
print("PASS WW.EXE partial record writes before dialog")
snapshots = []
errors, exited = capture(words(0, 1), 6, record, snapshots)
assert exited and snapshots == [bytes([0xa5]) * 8]
assert errors[0][0] == b"Could not read base set array (02\t0)\n\nAbort game?"
print("PASS WW.EXE zero-size item")

snapshots = []
errors, exited = capture(words(2, 1) + b"\x37", 6, "mov $0x444e3c,%esi", snapshots, 0x4d5b78)
assert exited and snapshots == [b"\x37" + bytes([0xa5]) * 7]
assert errors == [(b"Could not read terrain map (02\t0)\n\nAbort game?", b"An ERROR has occurred", 0x14)]
print("PASS WW.EXE partial terrain map")

# 0x446814 reads the last single-player table, twelve dwords.
errors, exited = capture(words(4, 12) + bytes(47), 6, "mov $0x446814,%esi")
assert exited and errors == [(b"Could not read inn packages (02\t44)\n\nAbort game?",
                             b"An ERROR has occurred", 0x14)], errors
print("PASS WW.EXE partial inn packages")

# 0x445d70 receives EAX stream. Skip frames, time and players using
# empty arrays. Both following calls use EDX 0x4b274c with distinct labels.
for n, name in enumerate((b"rightclicked", b"selid")):
    payload = words(4, 0, 4, 0, 257, 0) + words(2, 0) * n
    errors, exited = capture(payload, 6, "mov $0x445d70,%esi")
    assert exited and errors == [(b"could not read " + name + b" info (00)\n\nAbort game?",
                                  b"An ERROR has occurred", 0x14)], errors
print("PASS WW.EXE shared selection address labels")

# Single-player Save at 0x448990 (no arguments, plain RET). Accept
# the chooser, fail fopen and capture ECX at the first fwrite on No.
put(0x4b66ec, words(0))
put(0x4445b0, assemble("mov $1,%eax;ret"))
put(0x49aa70, assemble("""
    cmp $0x4b48e2,%eax
    jne 1f
    cmp $0x4b1084,%edx
    jne 1f
    xor %eax,%eax
    ret
1:  ud2
"""))
# Keep the actual prologue through MOV EBP,ECX. Stop immediately
# before MOV EAX,[ECX+0x10] so the guest never reads the null page.
put(0x49ad8e, assemble("""
    cmp $0x4b08e8,%eax
    jne 1f
    cmp $6,%ebx
    jne 1f
    cmp $1,%edx
    jne 1f
    test %ecx,%ecx
    jne 1f
    mov $0xe9,%dx
    mov $2,%al
    out %al,%dx
    mov $1,%eax
    out %eax,$0xf4
    hlt
1:  ud2
"""))
def abort_prompt(message):
    return message + b"\n\nAbort game?", b"An ERROR has occurred", 0x14

for answer, stop in ((6, 1), (7, 2)):
    result = capture(b"", answer, "mov $0x448990,%esi")
    assert result == ([abort_prompt(b"Cannot write game data.")], stop), result
print("PASS WW.EXE failed save open and null stream at first write")

# Fail one fwrite at a time. EAX source, EDX size, EBX count,
# ECX stream, plain RET. Return the number of whole items written.
put(0x49ad84, assemble("""
    decl 0x388040
    je 1f
    mov %ebx,%eax
    ret
1:  xor %eax,%eax
    ret
"""))
def failed_write(entry, messages):
    for step, message in enumerate(messages, 1):
        for answer in (6, 7):
            put(0x388040, words(step))
            result = capture(b"", answer, entry)
            assert result == ([abort_prompt(message)], int(answer == 6)), result

failed_write("mov $0x444ac0,%esi", [b"Could not write save info (00)",
                                   b"Could not write save info (01)"])
# 0x444b28 passes EBP (the record source) as %s for metadata
# errors and the stack label for payload errors. Use distinct strings.
put(0x388300, b"sample\0\0")
failed_write("""
    push $0x4b0a8c
    mov $0x388300,%edx
    mov $4,%ebx
    mov $2,%ecx
    mov $0x444b28,%esi
""", [b"could not write sample info (00)", b"could not write sample info (01)",
      b"could not write base set array (03 0)", b"could not write base set array (03 4)"])
print("PASS WW.EXE header and record write failures")

# Actual first table writer, EAX stream, plain RET. The source bytes
# differ from the label passed at 0x444e02.
put(0x4da4e0, b"ABC\0\0\0\0\0")
failed_write("mov $0x444dfc,%esi", [
    b"could not write ABC info (00)", b"could not write ABC info (01)",
    b"could not write base set array (03 0)", b"could not write base set array (03 1)",
])
print("PASS WW.EXE first table write failures")
