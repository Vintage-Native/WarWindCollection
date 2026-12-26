// The 40 cases of 0x46060c (TASKS 2.1k6 part 7), one function per case, named by scenario id. Each
// follows its instructions in order; the comments give the original addresses of reads that can fail.

#include "core/script_frame.hpp"

namespace ww1 {
namespace {

// id 1 (side 0, mission 0), 0x4606da-0x460a72.
void case_1(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 0, 1, 0);
    f.ai(4, 2, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 4, -1, 0, 0, 0x3a, 0xa1);  // 0x460753
    f.flag_and_free({{0x400, 1}, {0x2000, 1}});
    f.list = f.scan(2, 4, -1, 0x60, 0x30, 0x88, 0xa6);  // 0x4607ed
    f.copy_to(8, f.list);
    f.group(f.local(8, 0x46081d));
    f.copy_to(0xc, f.list);
    f.args = 0;
    f.arg(1, 0);
    f.arg(0x100, 0);
    f.arg(4, 2);
    f.each(4, 9, f.local(0xc, 0x46084f), 1);  // 0x4608c4
    f.copy_to(0x10, f.list);
    const std::uint32_t third = f.local(0x10, 0x4608fb);
    f.args = 0;
    f.arg(0, 0);
    f.arg(0xbf, 0);
    f.arg(0x8c, 0);
    f.arg(2, 2);
    f.each(4, 2, f.list, 1);  // 0x460989: the scan list itself (its nodes freed)
    f.args = 0;
    const std::uint32_t a = f.pair(0, 0xbe), b = f.pair(0xbf, 0xbf);  // 0x4609a2, 0x4609b0
    f.arg(5, 2);
    f.arg(b, 4);
    f.arg(a, 4);
    f.arg(4, 0);
    f.each(7, 8, third, 0);  // 0x460a55
    f.args = 0;
}

// id 2 (side 0, mission 1), 0x460a73-0x460d8e.
void case_2(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);
    f.ai(3, 0, 1, 0);
    f.ai(4, 2, 1, 0);
    f.ai(5, 2, 0x11, 0);
    f.ai(5, 2, 0x11, 0);  // 0x460ad5: the same block set up twice
    f.list = 0;           // 0x460afc
    f.push(f.list, f.cell(2, 0xad, 7));  // 0x460aff: pushed even when the lookup gives 0
    f.push(f.list, f.cell(2, 0xad, 9));  // 0x460b1f
    f.args = 0;
    f.arg(1, 2);
    f.arg(0xff, 0);
    f.arg(2, 0);
    f.arg(f.local_player(0x460b93), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x460bdd
    f.list = f.scan(2, 4, -1, 0x2a, 0x62, 0x2b, 0x63);  // 0x460c02
    f.args = 0;
    f.arg(1, 2);
    f.arg(0xff, 0);
    f.arg(7, 0);
    f.arg(f.local_player(0x460c6f), 0);
    f.arg(2, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x460cb9
    f.list = f.scan(2, 0, 0xb, 0xa0, 0xa7, 0xb4, 0xb9);  // 0x460cde
    f.group(f.list);                                   // 0x460ce6
    f.list = f.scan(2, 5, 1, 0, 0, 0xbf, 0xbf);         // 0x460d08
    f.flag_and_group_free(0x400, 1, 0x14, 0x460d4a);    // 0x460d18
}

// id 8 (side 1, mission 0), 0x461bd4-0x461f8d.
void case_8(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 0, 1, 0);
    f.ai(4, 2, 1, 0);
    f.ai(5, 2, 1, 0);
    f.list = f.scan(2, 5, -1, 0, 0, 0xbf, 0xbf);    // 0x461c53
    f.flag_and_group_free(0x400, 1, 0x18, 0x461c91);  // 0x461c5f
    f.list = f.scan(2, 4, -1, 0x19, 0x35, 0x1f, 0x3a);  // 0x461ce6
    f.copy_to(0x1c, f.list);                          // 0x461cfb
    f.group(f.list);                                  // 0x461d1e
    f.arg(1, 2);  // 0x461d2c: the first chain of this case links to the prologue's zero
    f.arg(0xff, 0);
    f.arg(5, 0);
    f.arg(f.local_player(0x461d7a), 0);
    f.arg(2, 0);
    f.trigger(1, 2, f.local(0x1c, 0x461d28), 1, 1);  // 0x461dc0: the copy, not the scan list
    f.list = f.scan(2, 4, -1, 0, 0, 0xbf, 0x34);
    f.flag_and_free({{0x400, 1}});  // 0x461dfa
    f.list = f.scan(2, 4, -1, 0, 0x3b, 0xbf, 0xbf);
    f.flag_and_free({{0x400, 1}});  // 0x461e6b
    f.list = f.scan(2, 4, -1, 0, 0x35, 0x18, 0x3a);
    f.flag_and_free({{0x400, 1}});  // 0x461ed6
    f.list = f.scan(2, 4, -1, 0x20, 0x35, 0xbf, 0x3a);
    f.flag_and_free({{0x400, 1}});  // 0x461f4b
}

// id 3 (side 0, mission 2), 0x460d8f-0x46113c.
void case_3(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 0, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 3, 0x10, 1);
    f.ai(6, 2, 0x10, 0);
    f.list = f.scan(2, 6, -1, 0x92, 0x24, 0x99, 0x2b);  // 0x460e26
    f.args = 0;
    f.arg(1, 2);
    f.arg(0xff, 0);
    f.arg(0xa, 0);
    f.arg(f.local_player(0x460e93), 0);
    f.arg(2, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x460edd
    f.list = f.scan(2, 6, -1, 0x84, 5, 0x89, 0xa);  // 0x460f01
    f.args = 0;
    f.arg(1, 2);
    f.arg(0xff, 0);
    f.arg(0xf, 0);
    f.arg(f.local_player(0x460f6c), 0);
    f.arg(2, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x460fb6
    f.args = 0;  // 0x460fdd
    f.list = f.scan(2, 5, -1, 0x62, 0x76, 0x94, 0xa0);  // 0x460fe1
    f.flag_walk({{0x100, 1}});  // 0x460ffe: the nodes stay on the list
    const std::uint32_t houses = f.scan(1, 5, -1, 0x62, 0x76, 0x94, 0xa0);  // 0x461045
    f.arg(1, 2);
    f.arg(houses, 1);
    f.trigger(3, 2, f.list, 1, 1);  // 0x46109b
    f.list = f.scan(2, 0, 0xb, 0x51, 5, 0x60, 0xd);
    f.group(f.list);  // 0x4610bf
    f.list = f.scan(2, 0, 0xb, 0xb, 7, 0x15, 0xf);
    f.group(f.list);  // 0x4610e0
    f.list = f.scan(2, 0, 0xb, 5, 0x4a, 9, 0x51);
    f.group(f.list);  // 0x461104
    f.list = f.scan(2, 0, 0xb, 0xaf, 0x4e, 0xbe, 0xbe);
    f.group(f.list);  // 0x46112e
}

// id 4 (side 0, mission 3), 0x46113d-0x4614b5.
void case_4(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 3, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 3, -1, 0x7a, 0xa0, 0x8f, 0xae);  // 0x4611bc
    f.arg(1, 2);  // 0x4611d2: the first chain of this case links to the prologue's zero
    f.arg(0xff, 0);
    f.arg(8, 0);
    f.arg(f.local_player(0x46121c), 0);
    f.arg(2, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x461266
    f.list = f.scan(2, 3, -1, 0x1c, 0x6a, 0x23, 0x6f);
    f.group(f.list);  // 0x46128d
    f.list = f.scan(2, 3, -1, 0x35, 0x62, 0x3d, 0x68);
    f.group(f.list);  // 0x4612b4
    f.list = f.scan(2, 3, -1, 0x45, 0x53, 0x4d, 0x5b);
    f.group(f.list);  // 0x4612db
    f.list = f.scan(2, 3, -1, 0x14, 0x54, 0x28, 0x5f);
    f.group(f.list);  // 0x461302
    f.list = f.scan(2, 3, -1, 0x1a, 0x41, 0x30, 0x4a);
    f.group(f.list);  // 0x461329
    f.list = f.scan(2, 3, -1, 0x30, 0x41, 0x39, 0x4e);
    f.group(f.list);  // 0x461350
    f.list = f.scan(2, 3, -1, 0x3a, 0x42, 0x4d, 0x4c);
    f.group(f.list);  // 0x461377
    f.list = f.scan(2, 3, -1, 0x23, 0x2c, 0x2e, 0x39);
    f.group(f.list);  // 0x46139e
    f.list = f.scan(2, 3, -1, 0x36, 0x31, 0x3d, 0x3a);
    f.group(f.list);  // 0x4613c5
    f.args = 0;  // 0x4613e1
    f.list = f.scan(2, 3, -1, 0x14, 0x2c, 0x4d, 0x6f);  // 0x4613ea
    f.arg(3, 2);
    f.arg(0x64, 0);
    f.arg(0, 0);
    f.trigger(5, 4, f.list, 0, 0);  // 0x461459
    f.list = f.scan(2, 0, 0xb, 0xb2, 0x12, 0xb7, 0x19);
    f.group(f.list);  // 0x461480
    f.list = f.scan(2, 0, 0xb, 0x9a, 4, 0xa2, 0xf);
    f.group(f.list);  // 0x4614a7
}

// id 5 (side 0, mission 4), 0x4614b6-0x46183c.
void case_5(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 2, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 0, 7, 6, 0x64, 0x23, 0x84);  // 0x461533
    const std::uint32_t markers = f.scan(6, 0, -1, 0xc, 0x73, 0x12, 0x78);  // 0x461555: type 6
    f.args = 0;
    f.arg(1, 2);
    f.arg(markers, 1);
    f.trigger(6, 2, f.list, 1, 1);  // 0x4615b4
    f.list = f.scan(2, 3, -1, 0x32, 0x83, 0x46, 0x8c);  // 0x4615d9
    f.flag_and_free({{0x200, 1}});                       // 0x4615f4
    f.list = f.scan(2, 3, -1, 0x91, 0x66, 0xa6, 0x6e);  // 0x46164a
    f.flag_and_free({{0x200, 1}});                       // 0x461665
    f.list = f.scan(2, 3, -1, 0x76, 0xa4, 0x85, 0xb1);
    f.group(f.list);  // 0x4616c9
    f.list = f.scan(2, 3, -1, 0x74, 0xb2, 0x86, 0xbe);
    f.group(f.list);  // 0x4616f9
    f.list = f.scan(2, 3, -1, 0x88, 0xad, 0x9f, 0xbe);
    f.group(f.list);  // 0x461729
    f.list = f.scan(2, 3, -1, 0x8d, 0x96, 0x9b, 0xa8);
    f.group(f.list);  // 0x461759
    f.list = f.scan(2, 3, -1, 0x9e, 0x91, 0xbe, 0xa7);
    f.group(f.list);  // 0x461789
    f.list = f.scan(2, 3, -1, 0xa4, 0xa9, 0xbf, 0xbb);
    f.group(f.list);  // 0x4617b9
    f.list = f.scan(2, 0, -1, 0, 0, 0xbf, 0xbf);  // 0x4617d8
    f.flag_and_free_skip(0xa, 0x4617ee, {{0x200, 1}});  // 0x4617e8
}

// id 6 (side 0, mission 5), 0x46183d-0x461a33.
void case_6(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 0, 1, 0);
    f.ai(4, 2, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 0, 0xb, 0x68, 6, 0x74, 0xe);
    f.group(f.list);  // 0x4618bb
    f.list = f.scan(2, 0, 0xb, 0x15, 0x20, 0x29, 0x2e);
    f.group(f.list);  // 0x4618df
    f.list = f.scan(2, 0, 0xb, 0x2b, 0x38, 0x3a, 0x40);
    f.group(f.list);  // 0x461903
    f.args = 0;  // 0x46192a
    f.list = f.scan(2, 4, -1, 0x18, 0xa8, 0x44, 0xbd);  // 0x46192e
    const std::uint32_t first = f.pair(0x32, 0xb3);   // 0x461936
    const std::uint32_t second = f.pair(0x36, 0xb6);  // 0x461942
    f.arg(1, 0);
    f.arg(0x100, 0);
    f.arg(4, 2);
    f.arg(second, 4);
    f.arg(first, 4);
    f.arg(f.local_player(0x4619f6), 0);
    f.trigger(7, 9, f.list, 1, 1);  // 0x461a25
}

// id 7 (side 0, mission 6), 0x461a34-0x461bd3.
void case_7(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 0, 1, 0);
    f.ai(4, 2, 1, 0);
    f.ai(5, 2, 1, 0);
    f.list = f.scan(2, 4, -1, 0xa9, 0x72, 0xb5, 0x7b);  // 0x461ab3
    const std::uint32_t second = f.scan(2, 5, -1, 0x7a, 0xa3, 0x86, 0xab);  // 0x461adf
    // 0x461ae4: the second list is linked after the last node of the first.
    f.link_after_last(f.list, second, 0x461ae9, 0x461af2, 0x461afd);
    f.args = 0;  // 0x461b08
    const std::uint32_t first = f.pair(0x90, 0x8f);  // 0x461b0c
    const std::uint32_t other = f.pair(0x97, 0x9a);  // 0x461b1a
    f.arg(1, 2);
    f.arg(other, 4);
    f.arg(first, 4);
    f.arg(f.local_player(0x461b96), 0);
    f.trigger(7, 2, f.list, 1, 1);  // 0x461bc5
}

// id 9 (side 1, mission 1), 0x461f8e-0x4628ef.
void case_9(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 0, 1, 0);
    f.ai(4, 2, 1, 0);
    f.ai(5, 0, 1, 0);
    // Eight triggers of one shape (0x462007 ... 0x462633): a scan of owner 4 over a small rectangle, the
    // argument chain [t 0x64 2:2 x 0xbf 0] built in reverse, condition 5 and action 2.
    const auto trigger_at = [&](std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1,
                                std::uint32_t x, std::uint32_t t) {
        f.list = f.scan(2, 4, -1, x0, y0, x1, y1);
        f.args = 0;
        f.arg(0, 0);
        f.arg(0xbf, 0);
        f.arg(x, 0);
        f.arg(2, 2);
        f.arg(0x64, 0);
        f.arg(t, 0);
        f.trigger(5, 2, f.list, 1, 1);
    };
    trigger_at(0x2d, 4, 0x2d, 4, 0x2d, 0);          // 0x4620cb
    trigger_at(0x53, 5, 0x53, 5, 0x4e, 0x64);       // 0x4621ab
    trigger_at(0x98, 9, 0x98, 9, 0x98, 0xc8);       // 0x46228e
    trigger_at(0x35, 1, 0x36, 2, 0x35, 0x12c);      // 0x46236e
    trigger_at(0x59, 0, 0x5a, 1, 0x5f, 0x190);      // 0x46244e
    trigger_at(0x9a, 5, 0x9c, 5, 0x9b, 0x1f4);      // 0x462531
    trigger_at(0x26, 0, 0x28, 2, 0x27, 0x258);      // 0x462611
    trigger_at(0x9b, 0, 0x9c, 2, 0x9b, 0x2bc);      // 0x4626f4
    f.list = f.scan(2, 4, -1, 0, 0, 0xbf, 0xbf);  // 0x462716
    while (f.list != 0) {                         // 0x462731
        const std::uint32_t node = f.list;
        // 0x462746: the unit's word at +0x10 becomes 2; then bit 0x100 of U.+0x23 is cleared (op 2).
        const std::uint32_t unit = f.m.u16(0x5044a2 + 0x7c * f.m.u32(node, 0), 0);
        f.m.w16(0x4ea7b0 + 0x78 * unit, 2, 0x462746);
        f.unit_flag(node, 0x100, 2);              // 0x462768
        f.list = f.m.u32(node + 4, 0);
        f.heap.free(node);
    }
    f.list = f.scan(2, 4, -1, 0x25, 0, 0x9d, 0xa);  // 0x4627a0
    f.flag_and_free({{0x100, 1}});                  // 0x4627bb
    f.list = f.scan(2, 4, -1, 0, 0, 0xbf, 0xbf);    // 0x462811
    f.args = 0;
    const std::uint32_t first = f.pair(0, 0xbe);       // 0x462824
    const std::uint32_t second = f.pair(0xbf, 0xbf);  // 0x462832
    f.arg(5, 2);
    f.arg(second, 4);
    f.arg(first, 4);
    f.arg(4, 0);
    f.each(7, 8, f.list, 0);  // 0x4628d2
    f.args = 0;               // 0x4628e2
}

// id 10 (side 1, mission 2), 0x4628f0-0x462b1e.
void case_10(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 2, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 3, 1, 1);
    f.list = f.scan(2, 0, 0xb, 4, 0, 0x1e, 0x19);
    f.group(f.list);  // 0x462971
    f.list = f.scan(2, 0, 0xb, 0, 0, 0xbf, 0xbf);
    f.flag_and_free({{0x100, 1}});  // 0x4629ab
    f.list = f.scan(2, 5, -1, 0x70, 0, 0x96, 0x19);
    f.group(f.list);  // 0x462a09
    f.list = f.scan(2, 5, -1, 0x70, 0, 0x96, 0x19);  // 0x462a2b: scanned again, kept for the trigger
    const std::uint32_t markers = f.scan(6, 0, -1, 0xd, 3, 0x19, 0x10);  // 0x462a4b
    const std::uint32_t others = f.scan(5, 0, -1, 0xd, 3, 0x19, 0x10);   // 0x462a69
    f.link_after_last(markers, others, 0x462a72, 0x462a7b, 0x462a86);
    f.args = 0;
    f.arg(1, 2);
    f.arg(markers, 1);
    f.trigger(6, 2, f.list, 1, 1);  // 0x462ae3
    f.list = f.scan(2, 3, -1, 0x37, 0x50, 0x9d, 0xac);
    f.group(f.list);  // 0x462b10
}

// id 11 (side 1, mission 3), 0x462b1f-0x462e3f.
void case_11(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 0, 0);  // 0x462b2f: flags 0
    f.ai(3, 0, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 2, 1, 0);
    f.list = f.scan(2, 2, -1, 0, 0, 0xbf, 0xbf);  // 0x462b95
    f.flag_walk({{0x100, 1}});                    // 0x462bb2: the nodes stay; the list is a trigger's things
    const std::uint32_t houses = f.scan(1, 2, -1, 0, 0, 0xbf, 0xbf);  // 0x462bf6
    f.arg(2, 0);  // 0x462c04: the first chain of this case links to the prologue's zero
    f.arg(0x100, 0);
    f.arg(4, 2);
    f.arg(houses, 1);
    f.trigger(3, 9, f.list, 1, 1);  // 0x462c82
    f.copy_to(0x20, f.list);        // 0x462c95
    f.args = 0;                     // 0x462ccd
    const std::uint32_t markers = f.scan(6, 0, -1, 0x17, 0xb3, 0x17, 0xb3);  // 0x462cd1
    f.arg(2, 0);
    f.arg(0x100, 0);
    f.arg(4, 2);
    f.arg(markers, 1);
    f.trigger(6, 9, f.local(0x20, 0x462cdf), 1, 1);  // 0x462d5f: the copy of the units, not the list
    f.list = f.scan(2, 5, -1, 0, 0, 0xbf, 0xbf);    // 0x462d81
    const std::uint32_t others = f.scan(6, 0, -1, 1, 3, 0x56, 0x2c);  // 0x462da1
    f.args = 0;
    f.arg(2, 0);
    f.arg(0x100, 0);
    f.arg(4, 2);
    f.arg(others, 1);
    f.trigger(6, 9, f.list, 1, 1);  // 0x462e31
}

// id 12 (side 1, mission 4), 0x462e40-0x46301a.
void case_12(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 0, 1, 0);
    f.ai(4, 2, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 2, -1, 0, 0, 0x3a, 0x32);  // 0x462eb3
    f.flag_walk({{0x100, 1}});                    // 0x462ed0: the nodes stay; the list is the trigger's things
    const std::uint32_t houses = f.scan(1, 2, -1, 0, 0, 0x3a, 0x32);  // 0x462f0e
    f.arg(2, 0);  // 0x462f1c: the first chain of this case links to the prologue's zero
    f.arg(0x100, 0);
    f.arg(4, 2);
    f.arg(houses, 1);
    f.trigger(3, 9, f.list, 1, 1);  // 0x462f9a
    f.list = f.scan(2, 0, 0xb, 0, 0, 0xbf, 0xbf);  // 0x462fb9
    f.flag_and_free({{0x200, 1}});                 // 0x462fd8
}

// id 13 (side 1, mission 5), 0x46301b-0x4632d5.
void case_13(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 0, 1, 0);
    f.ai(4, 2, 1, 0);
    f.ai(5, 0, 1, 0);
    f.ai(9, 3, 1, 1);    // 0x46308b: k 9 creates a thing (0x42c75c) when P[9].+0x70 is 0
    f.ai(0xa, 0, 1, 0);  // 0x46309e
    f.list = f.scan(2, 9, -1, 0xc, 0x64, 0x1d, 0x72);
    f.group(f.list);  // 0x4630c5
    f.list = f.scan(2, 9, -1, 0x16, 0x77, 0x22, 0x84);
    f.group(f.list);  // 0x4630ef
    f.list = f.scan(2, 9, -1, 0x15, 0x85, 0x32, 0x9b);
    f.group(f.list);  // 0x46311c
    f.list = f.scan(2, 4, -1, 0x22, 0xa0, 0x44, 0xb1);
    f.group(f.list);  // 0x463149
    f.list = f.scan(2, 4, -1, 0x37, 0x8e, 0x48, 0x9e);
    f.group(f.list);  // 0x463176
    f.list = f.scan(2, 4, -1, 0x22, 0x7a, 0x44, 0x8e);
    f.group(f.list);  // 0x4631a0
    f.list = f.scan(2, 4, -1, 0x27, 0x6a, 0x3d, 0x77);
    f.group(f.list);  // 0x4631c7
    f.list = f.scan(2, 4, -1, 0x1a, 0x5f, 0x36, 0x69);
    f.group(f.list);  // 0x4631ee
    f.list = f.scan(2, 4, -1, 2, 0x53, 0x28, 0x5e);
    f.group(f.list);  // 0x463212
    f.list = f.scan(2, 4, -1, 0x33, 0x46, 0x41, 0x51);
    f.group(f.list);  // 0x463239
    f.list = f.scan(2, 4, -1, 0x75, 0, 0x91, 0x12);  // 0x46325b
    f.copy_to(0x24, f.list);                         // 0x463270
    f.arg(1, 2);                                     // 0x463299: links to the prologue's zero
    f.trigger(8, 2, f.local(0x24, 0x463295), 1, 1);  // 0x4632bf: the copy, not the list
    f.group(f.list);                                 // 0x4632c7: the scan list itself
}

// id 14 (side 1, mission 6), 0x4632d6-0x4636c6.
void case_14(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);
    f.ai(3, 0, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 2, -1, 3, 0xa0, 0xd, 0xa8);  // 0x463332
    f.group(f.list);                                 // 0x463357
    f.args = 0;                                      // 0x46336c: written before the scan
    f.list = f.scan(2, 2, -1, 6, 1, 0x65, 0x64);  // 0x46335c
    f.arg(3, 2);     // 0x46338f
    f.arg(0x64, 0);  // 0x4633a6
    f.arg(0, 0);     // 0x4633be
    f.trigger(5, 4, f.list, 0, 0);  // 0x4633e8
    // Then twenty rectangles of owner 2, every subtype, each grouped (0x4633ed ... 0x4636b8).
    f.list = f.scan(2, 2, -1, 0xf, 0x60, 0x19, 0x64);  // 0x4633ed
    f.group(f.list);                                     // 0x46340c
    f.list = f.scan(2, 2, -1, 6, 0x46, 0xc, 0x4c);  // 0x463411
    f.group(f.list);                                   // 0x463430
    f.list = f.scan(2, 2, -1, 0xe, 0x2b, 0x14, 0x2f);  // 0x463435
    f.group(f.list);                                      // 0x463454
    f.list = f.scan(2, 2, -1, 5, 0x18, 0xc, 0x1f);  // 0x463459
    f.group(f.list);                                    // 0x463478
    f.list = f.scan(2, 2, -1, 8, 9, 0x10, 0x12);  // 0x46347d
    f.group(f.list);                                // 0x46349c
    f.list = f.scan(2, 2, -1, 0x1f, 0x47, 0x23, 0x49);  // 0x4634a1
    f.group(f.list);                                      // 0x4634c0
    f.list = f.scan(2, 2, -1, 0x3a, 0x1f, 0x46, 0x24);  // 0x4634c5
    f.group(f.list);                                      // 0x4634e4
    f.list = f.scan(2, 2, -1, 0x2c, 1, 0x32, 9);  // 0x4634e9
    f.group(f.list);                               // 0x463508
    f.list = f.scan(2, 2, -1, 0x37, 2, 0x3e, 8);  // 0x46350d
    f.group(f.list);                               // 0x46352c
    f.list = f.scan(2, 2, -1, 0x33, 0xa, 0x3b, 0x12);  // 0x463531
    f.group(f.list);                                     // 0x463550
    f.list = f.scan(2, 2, -1, 0x3b, 0x10, 0x44, 0x1b);  // 0x463555
    f.group(f.list);                                      // 0x463574
    f.list = f.scan(2, 2, -1, 0x46, 0x16, 0x4a, 0x1d);  // 0x463579
    f.group(f.list);                                      // 0x463598
    f.list = f.scan(2, 2, -1, 0x22, 0x4b, 0x2e, 0x54);  // 0x46359d
    f.group(f.list);                                      // 0x4635bc
    f.list = f.scan(2, 2, -1, 0x1e, 0x22, 0x29, 0x2b);  // 0x4635c1
    f.group(f.list);                                      // 0x4635e0
    f.list = f.scan(2, 2, -1, 0x4f, 0x16, 0x59, 0x1e);  // 0x4635e5
    f.group(f.list);                                      // 0x463604
    f.list = f.scan(2, 2, -1, 0x61, 0xe, 0x63, 0x13);  // 0x463609
    f.group(f.list);                                     // 0x463628
    f.list = f.scan(2, 2, -1, 0x5f, 0x2b, 0x65, 0x32);  // 0x46362d
    f.group(f.list);                                      // 0x46364c
    f.list = f.scan(2, 2, -1, 0x34, 0x45, 0x39, 0x49);  // 0x463651
    f.group(f.list);                                      // 0x463670
    f.list = f.scan(2, 2, -1, 0x2a, 0x46, 0x2e, 0x48);  // 0x463675
    f.group(f.list);                                      // 0x463694
    f.list = f.scan(2, 2, -1, 0x35, 0x3c, 0x3b, 0x3f);  // 0x463699
    f.group(f.list);                                      // 0x4636b8
}

// id 59 (side 1, mission 7), 0x465c17-0x465cce.
void case_59(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);  // 0x465c35
    f.ai(3, 2, 1, 0);
    f.list = f.scan(2, 0, -1, 0, 0, 0xbf, 0xbf);      // 0x465c50
    f.flag_and_free_skip(0xa, 0x465c80, {{0x200, 1}});  // 0x465c7a
}

// id 64 (side 1, mission 8), 0x465ccf-0x465f31.
void case_64(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 4, 1, 1);  // 0x465cf0
    f.ai(3, 0, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    // 0x465d2e: its list reaches [esp] only at 0x465d62 and is overwritten at 0x465d6d, so its nodes leak.
    f.list = f.scan(2, 2, -1, 0x8a, 5, 0x8c, 5);
    f.list = f.scan(2, 2, -1, 0x37, 1, 0x3d, 1);  // 0x465d4d
    f.args = 0;                                    // 0x465d77
    f.arg(1, 2);
    f.arg(0xff, 0);
    f.arg(1, 0);
    f.arg(f.local_player(0x465dca), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x465e18
    f.list = f.scan(2, 2, -1, 0x72, 1, 0x75, 1);  // 0x465e1d
    f.args = 0;                                    // 0x465e43
    f.arg(1, 2);
    f.arg(0xff, 0);
    f.arg(6, 0);
    f.arg(f.local_player(0x465e96), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x465ee4
    // Two more scans whose lists nothing reads (0x465ee9, 0x465f05): the first is overwritten at 0x465f25.
    f.list = f.scan(2, 2, -1, 0x46, 1, 0x48, 1);
    f.list = f.scan(2, 2, -1, 0x63, 1, 0x66, 1);
}

// id 75 (side 1, mission 9), 0x465f32-0x466811.
void case_75(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);  // 0x465f50
    f.ai(3, 0, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    // Five triggers of condition 7 (0x46621b, 0x4663ce, 0x4664b2, 0x466590, 0x466671): a scan of owner 2,
    // two word pairs, the chain [LP, pair, pair, 1:2] and 0x4603dc(7, 2, things, 1, 1).
    const auto pair_trigger = [&](std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1,
                                  std::uint16_t ax, std::uint16_t ay, std::uint16_t bx, std::uint16_t by,
                                  std::uint32_t at) {
        f.list = f.scan(2, 2, -1, x0, y0, x1, y1);
        f.args = 0;
        const std::uint32_t first = f.pair(ax, ay);
        const std::uint32_t second = f.pair(bx, by);
        f.arg(1, 2);
        f.arg(second, 4);
        f.arg(first, 4);
        f.arg(f.local_player(at), 0);
        f.trigger(7, 2, f.list, 1, 1);
    };
    f.list = f.scan(2, 2, -1, 0x10, 0xb8, 0x1d, 0xbf);  // 0x465f8e
    f.args = 0;                                         // 0x465fbf
    f.arg(1, 2);
    f.arg(0xff, 0);
    f.arg(3, 0);
    f.arg(f.local_player(0x466018), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x466062
    f.list = f.scan(2, 2, -1, 4, 0xae, 0xf, 0xb5);  // 0x466067
    f.args = 0;                                      // 0x466093
    f.arg(1, 2);
    f.arg(0x15, 0);
    f.arg(1, 0);
    f.arg(f.local_player(0x4660ea), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x466134
    pair_trigger(1, 0x9b, 9, 0xaa, 0, 0x84, 0x13, 0x89, 0x4661ec);      // 0x466139 ... 0x46621b
    f.list = f.scan(2, 2, -1, 0xb4, 0x16, 0xbe, 0x20);  // 0x466220
    f.args = 0;                                         // 0x466249
    f.arg(1, 2);
    f.arg(0x16, 0);
    f.arg(1, 0);
    f.arg(f.local_player(0x4662a0), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x4662ea
    pair_trigger(0xb2, 4, 0xbb, 0xc, 0xa1, 0x1f, 0xa5, 0x25, 0x46639f);  // 0x4662ef ... 0x4663ce
    pair_trigger(0x92, 0, 0xa0, 5, 0xb, 0x63, 0xf, 0x6b, 0x466483);      // 0x4663d3 ... 0x4664b2
    pair_trigger(0, 0x19, 0xc, 0x29, 4, 0x28, 6, 0x2d, 0x466561);        // 0x4664b7 ... 0x466590
    pair_trigger(0x19, 2, 0x26, 0xd, 0x24, 0xa, 0x27, 0xc, 0x466642);    // 0x466595 ... 0x466671
    // Five scans whose lists nothing reads (0x466676 ... 0x46671f): each reaches [esp] at 0x4666ad,
    // 0x4666d3, 0x4666f9, 0x466719 and 0x466733, and the last is overwritten at 0x466747.
    f.list = f.scan(2, 2, -1, 0x5a, 0x9a, 0x5c, 0x9c);
    f.list = f.scan(2, 2, -1, 0x7e, 0x79, 0x7e, 0x79);
    f.list = f.scan(2, 2, -1, 0x6f, 0x84, 0x6f, 0x84);
    f.list = f.scan(2, 2, -1, 0x58, 0x84, 0x61, 0x88);
    f.list = f.scan(2, 2, -1, 0x38, 0x60, 0x38, 0x60);
    f.list = f.scan(2, 0, -1, 0, 0, 0xbf, 0xbf);  // 0x466724
    f.flag_and_free({{0x200, 1}});                 // 0x46675d
    f.list = f.scan(2, 2, -1, 0, 0, 0xbf, 0xbf);  // 0x466796
    f.flag_and_free({{0x200, 1}});                 // 0x4667cf
}

// id 15 (side 2, mission 0), 0x4636c7-0x463b3d.
void case_15(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);  // 0x4636e5
    f.ai(3, 2, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 3, -1, 0, 0, 0xbf, 0xbf);                      // 0x463726: units of owner 3
    const std::uint32_t houses = f.scan(1, 3, -1, 0, 0, 0xbf, 0xbf);  // 0x463748
    const std::uint32_t markers = f.scan(5, 0, 1, 0, 0, 0xbf, 0xbf);  // 0x46376e: type 5, subtype 1
    // 0x46378f: the houses are linked after the last node of the markers.
    f.link_after_last(markers, houses, 0x463791, 0x46379a, 0x4637a3);
    f.flag_walk({{0x100, 1}});  // 0x4637b9: the nodes stay on the list
    f.args = 0;                 // 0x4637ec
    f.arg(2, 0);
    f.arg(0x100, 0);
    f.arg(4, 2);
    f.arg(markers, 1);
    f.trigger(3, 9, f.list, 1, 1);  // 0x463875
    f.list = f.scan(2, 3, -1, 0, 0, 0xbf, 0xbf);  // 0x46387a
    f.args = 0;                                 // 0x4638a6
    f.arg(2, 0);
    f.arg(0x100, 0);
    f.arg(4, 2);
    f.arg(f.local_player(0x4638fb), 0);
    f.trigger(0xb, 9, f.list, 1, 1);  // 0x46392a
    f.list = f.scan(2, 2, -1, 0x2b, 4, 0x30, 9);  // 0x46392f
    f.copy_to(0x28, f.list);                       // 0x46395b
    f.group(f.list);                               // 0x46397e
    f.args = 0;                                    // 0x46398a
    f.arg(1, 2);                                   // 0x46398e: EDX set at 0x463979, kept by 0x42b314
    f.arg(0xff, 0);
    f.arg(3, 0);
    f.arg(f.local_player(0x4639e7), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.local(0x28, 0x463999), 1, 1);  // 0x463a2d: the copy, not the list
    f.list = f.scan(2, 2, -1, 0x15, 0x9a, 0x18, 0x9d);  // 0x463a32
    f.copy_to(0x2c, f.list);                            // 0x463a64
    f.group(f.list);                                    // 0x463a82
    f.args = 0;                                         // 0x463a8e
    f.arg(1, 2);
    f.arg(0xff, 0);
    f.arg(3, 0);
    f.arg(f.local_player(0x463ae9), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.local(0x2c, 0x463a97), 1, 1);  // 0x463b2f
}

// id 16 (side 2, mission 1), 0x463b3e-0x463bd0.
void case_16(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 3, 1, 1);  // 0x463b6f
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 3, -1, 0x71, 0x55, 0xb5, 0xac);  // 0x463b9a
    f.group(f.list);                                    // 0x463bc2
}

// id 17 (side 2, mission 2), 0x463bd1-0x463e43.
void case_17(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 0, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 2, 1, 0);  // 0x463c2b
    f.list = f.scan(2, 0, 0xb, 0x61, 0x87, 0x77, 0x91);  // 0x463c30
    f.group(f.list);                                     // 0x463c55
    f.list = f.scan(2, 5, -1, 0x6e, 0, 0x9c, 0x23);  // 0x463c5a
    f.flag_walk({{0x100, 1}});                       // 0x463c94: the nodes stay on the list
    f.arg(1, 2);  // 0x463cc5: the first chain of this case links to the prologue's zero
    f.arg(0xff, 0);
    f.arg(3, 0);
    f.arg(f.local_player(0x463d13), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.list, 0, 0);  // 0x463d5d
    f.list = f.scan(2, 5, -1, 0x58, 0xa3, 0x84, 0xbf);  // 0x463d62
    f.args = 0;                                          // 0x463d94
    f.arg(1, 2);
    f.arg(0xff, 0);
    f.arg(3, 0);
    f.arg(f.local_player(0x463deb), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.list, 0, 0);  // 0x463e35
}

// id 18 (side 2, mission 3), 0x463e44-0x46403e: ten rectangles of owner 3, each grouped.
void case_18(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 2, 1, 0);  // 0x463e78
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 3, -1, 0x73, 0x78, 0x80, 0x87);  // 0x463ea3
    f.group(f.list);                                     // 0x463ecb
    f.list = f.scan(2, 3, -1, 0x98, 0x59, 0xa4, 0x6a);  // 0x463ed0
    f.group(f.list);                                     // 0x463ef5
    f.list = f.scan(2, 3, -1, 0x8a, 0x10, 0x99, 0x18);  // 0x463efa
    f.group(f.list);                                     // 0x463f1f
    f.list = f.scan(2, 3, -1, 0x52, 0x3f, 0x5b, 0x49);  // 0x463f24
    f.group(f.list);                                     // 0x463f46
    f.list = f.scan(2, 3, -1, 0x44, 0x40, 0x4a, 0x45);  // 0x463f4b
    f.group(f.list);                                     // 0x463f6d
    f.list = f.scan(2, 3, -1, 0x31, 0x24, 0x39, 0x2c);  // 0x463f72
    f.group(f.list);                                     // 0x463f94
    f.list = f.scan(2, 3, -1, 0x1c, 0xd, 0x23, 0x13);  // 0x463f99
    f.group(f.list);                                    // 0x463fbb
    f.list = f.scan(2, 3, -1, 0x3b, 1, 0x4e, 0xe);  // 0x463fc0
    f.group(f.list);                                 // 0x463fe2
    f.list = f.scan(2, 3, -1, 0x46, 0x1d, 0x57, 0x24);  // 0x463fe7
    f.group(f.list);                                     // 0x464009
    f.list = f.scan(2, 3, -1, 0x53, 0xe, 0x5f, 0x18);  // 0x46400e
    f.group(f.list);                                    // 0x464030
}

// id 19 (side 2, mission 4), 0x46403f-0x464119.
void case_19(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);  // 0x46405d
    f.ai(3, 0, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 0, -1, 0, 0, 0xbf, 0xbf);       // 0x46409b
    f.flag_and_free_skip(0xa, 0x4640cb, {{0x200, 1}});  // 0x4640c5
}

// id 20 (side 2, mission 5), 0x46411a-0x464506.
void case_20(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);
    f.ai(3, 3, 1, 0);  // 0x46414b
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 2, -1, 0, 0, 0xbf, 0xbf);  // 0x464176
    f.flag_and_free({{0x400, 1}});                 // 0x4641ab
    f.args = 0;                                    // 0x4641fe: written before the scan
    f.list = f.scan(2, 3, -1, 1, 0x4a, 0x5b, 0xbe);  // 0x4641e4
    f.arg(3, 2);
    f.arg(0x64, 0);
    f.arg(0, 0);
    f.trigger(5, 4, f.list, 0, 0);  // 0x464276
    // Then fifteen rectangles of owner 3, each grouped (0x46427b ... 0x4644f8).
    f.list = f.scan(2, 3, -1, 7, 0x4a, 0x17, 0x5b);  // 0x46427b
    f.group(f.list);                                   // 0x46429d
    f.list = f.scan(2, 3, -1, 0x33, 0x5c, 0x40, 0x6a);  // 0x4642a2
    f.group(f.list);                                      // 0x4642c4
    f.list = f.scan(2, 3, -1, 0x1e, 0x5e, 0x2b, 0x64);  // 0x4642c9
    f.group(f.list);                                      // 0x4642eb
    f.list = f.scan(2, 3, -1, 7, 0x64, 0x1a, 0x74);  // 0x4642f0
    f.group(f.list);                                   // 0x464312
    f.list = f.scan(2, 3, -1, 0x40, 0xad, 0x52, 0xbb);  // 0x464317
    f.group(f.list);                                      // 0x46433f
    f.list = f.scan(2, 3, -1, 0x27, 0x6c, 0x2e, 0x70);  // 0x464344
    f.group(f.list);                                      // 0x464366
    f.list = f.scan(2, 3, -1, 0x18, 0x76, 0x2b, 0x80);  // 0x46436b
    f.group(f.list);                                      // 0x464390
    f.list = f.scan(2, 3, -1, 0x15, 0x8e, 0x28, 0xa1);  // 0x464395
    f.group(f.list);                                      // 0x4643bd
    f.list = f.scan(2, 3, -1, 7, 0x94, 0x12, 0xa3);  // 0x4643c2
    f.group(f.list);                                   // 0x4643ea
    f.list = f.scan(2, 3, -1, 1, 0xad, 0x14, 0xbd);  // 0x4643ef
    f.group(f.list);                                   // 0x464417
    f.list = f.scan(2, 3, -1, 0x17, 0xb3, 0x21, 0xbe);  // 0x46441c
    f.group(f.list);                                      // 0x464444
    f.list = f.scan(2, 3, -1, 0x23, 0xac, 0x35, 0xb4);  // 0x464449
    f.group(f.list);                                      // 0x464471
    f.list = f.scan(2, 3, -1, 0xe, 0x86, 0x10, 0x88);  // 0x464476
    f.group(f.list);                                     // 0x46449e
    f.list = f.scan(2, 3, -1, 0x46, 0x8d, 0x48, 0x8f);  // 0x4644a3
    f.group(f.list);                                      // 0x4644cb
    f.list = f.scan(2, 3, -1, 0x59, 0x96, 0x5b, 0x98);  // 0x4644d0
    f.group(f.list);                                      // 0x4644f8
}

// id 21 (side 2, mission 6), 0x464507-0x46471c: twelve rectangles of owner 2, each grouped.
void case_21(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);  // 0x464525
    f.ai(3, 0, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 2, -1, 0xa, 0x57, 0xf, 0x5a);  // 0x464563
    f.group(f.list);                                    // 0x464582
    f.list = f.scan(2, 2, -1, 0x1e, 0x55, 0x25, 0x5a);  // 0x464587
    f.group(f.list);                                      // 0x4645a6
    f.list = f.scan(2, 2, -1, 0x32, 0x52, 0x3e, 0x5b);  // 0x4645ab
    f.group(f.list);                                      // 0x4645ca
    f.list = f.scan(2, 2, -1, 0x29, 0x4b, 0x37, 0x55);  // 0x4645cf
    f.group(f.list);                                      // 0x4645ee
    f.list = f.scan(2, 2, -1, 0x23, 0x37, 0x3c, 0x3e);  // 0x4645f3
    f.group(f.list);                                      // 0x464612
    f.list = f.scan(2, 2, -1, 0x49, 0x23, 0x5a, 0x2c);  // 0x464617
    f.group(f.list);                                      // 0x464636
    f.list = f.scan(2, 2, -1, 0x3b, 0x18, 0x44, 0x21);  // 0x46463b
    f.group(f.list);                                      // 0x46465a
    f.list = f.scan(2, 2, -1, 0xc, 0x27, 0x11, 0x2b);  // 0x46465f
    f.group(f.list);                                     // 0x46467e
    f.list = f.scan(2, 2, -1, 0x1f, 0xc, 0x35, 0x1d);  // 0x464683
    f.group(f.list);                                     // 0x4646a2
    f.list = f.scan(2, 2, -1, 0x44, 2, 0x58, 0xd);  // 0x4646a7
    f.group(f.list);                                 // 0x4646c6
    f.list = f.scan(2, 2, -1, 0xd, 0x33, 0x1d, 0xe);  // 0x4646cb
    f.group(f.list);                                    // 0x4646ea
    f.list = f.scan(2, 2, -1, 0x42, 0x31, 0x44, 0x33);  // 0x4646ef
    f.group(f.list);                                      // 0x46470e
}

// id 22 (side 3, mission 0), 0x46471d-0x4649b2.
void case_22(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);  // 0x46473b
    f.ai(3, 0, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 2, -1, 0, 0, 0xbf, 0xbf);  // 0x464779
    f.flag_and_free({{0x400, 1}});                 // 0x4647ae
    f.list = f.scan(2, 2, -1, 0x78, 8, 0x80, 0xc);  // 0x4647e7
    f.group(f.list);                                 // 0x464809
    f.args = 0;                                      // 0x46481e: written before the scan
    f.list = f.scan(2, 2, -1, 0x23, 0x21, 0x23, 0x21);  // 0x46480e
    f.arg(1, 2);
    f.arg(0xff, 0);
    f.arg(5, 0);
    f.arg(f.local_player(0x46488b), 0);
    f.arg(2, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x4648d5
    f.args = 0;                                          // 0x4648ed
    f.list = f.scan(2, 2, -1, 0xb8, 0x46, 0xb8, 0x46);  // 0x4648da
    f.arg(1, 2);
    f.arg(0xff, 0);
    f.arg(7, 0);
    f.arg(f.local_player(0x46495a), 0);
    f.arg(2, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x4649a4
}

// id 23 (side 3, mission 1), 0x4649b3-0x464acf: four rectangles of owner 3, each grouped.
void case_23(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 0, 1, 0);
    f.ai(3, 2, 1, 0);  // 0x4649e7
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 3, -1, 0x4c, 0x8c, 0x58, 0x98);  // 0x464a12
    f.group(f.list);                                      // 0x464a3a
    f.list = f.scan(2, 3, -1, 0x5c, 0x73, 0x6c, 0x81);  // 0x464a3f
    f.group(f.list);                                      // 0x464a64
    f.list = f.scan(2, 3, -1, 0x67, 0x92, 0x7b, 0xa0);  // 0x464a69
    f.group(f.list);                                      // 0x464a91
    f.list = f.scan(2, 3, -1, 0x7a, 0x9b, 0x8f, 0xb2);  // 0x464a96
    f.group(f.list);                                      // 0x464ac1
}

// id 24 (side 3, mission 2), 0x464ad0-0x464c7a.
void case_24(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);
    f.ai(3, 0, 1, 0);
    f.ai(4, 2, 1, 0);  // 0x464b17
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 2, -1, 0x66, 0x49, 0x6b, 0x4f);  // 0x464b2f
    f.group(f.list);                                     // 0x464b4e
    f.list = f.scan(2, 2, -1, 0x88, 0x68, 0x8b, 0x6b);  // 0x464b53
    f.group(f.list);                                     // 0x464b75
    f.list = f.scan(2, 2, -1, 0, 0xb4, 2, 0xb6);  // 0x464b7a
    f.group(f.list);                                // 0x464b9c
    f.list = f.scan(2, 3, -1, 0, 0, 0xbf, 0xbf);  // 0x464ba1
    f.flag_walk({{0x100, 1}});                    // 0x464bdb: the nodes stay on the list
    f.arg(2, 0);  // 0x464c09: the first chain of this case links to the prologue's zero
    f.arg(0x100, 0);
    f.arg(4, 2);
    f.trigger(3, 9, f.list, 1, 1);  // 0x464c6c
}

// id 25 (side 3, mission 3), 0x464c7b-0x464da6: four rectangles of owner 4, each grouped.
void case_25(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);
    f.ai(3, 2, 1, 0);  // 0x464caf
    f.ai(4, 2, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 4, -1, 0x92, 0x8a, 0x9e, 0x9a);  // 0x464cdd
    f.group(f.list);                                      // 0x464d08
    f.list = f.scan(2, 4, -1, 0x99, 0x9c, 0xad, 0xa3);  // 0x464d0d
    f.group(f.list);                                      // 0x464d38
    f.list = f.scan(2, 4, -1, 0xa6, 0x89, 0xb8, 0x9a);  // 0x464d3d
    f.group(f.list);                                      // 0x464d68
    f.list = f.scan(2, 4, -1, 0x80, 0x94, 0x82, 0x96);  // 0x464d6d
    f.group(f.list);                                      // 0x464d98
}

// id 26 (side 3, mission 4), 0x464da7-0x4651c6.
void case_26(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);  // 0x464dc5
    f.ai(3, 0, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 2, -1, 0x32, 0x18, 0x3d, 0x25);  // 0x464e03
    f.group(f.list);                                     // 0x464e22
    f.list = f.scan(2, 2, -1, 0x1e, 0x34, 0x2a, 0x3d);  // 0x464e27
    f.group(f.list);                                     // 0x464e46
    f.list = f.scan(2, 2, -1, 8, 0x8f, 0x10, 0x94);  // 0x464e4b
    f.group(f.list);                                  // 0x464e70
    f.list = f.scan(2, 2, -1, 0x55, 0xb3, 0x5f, 0xb8);  // 0x464e75
    f.group(f.list);                                     // 0x464e9a
    f.list = f.scan(2, 2, -1, 0x55, 0x1b, 0x5b, 0x20);  // 0x464e9f
    f.group(f.list);                                     // 0x464ebe
    f.list = f.scan(2, 2, -1, 0xb6, 0x1d, 0xb8, 0x1f);  // 0x464ec3
    f.group(f.list);                                     // 0x464ee5
    f.args = 0;                                       // 0x464f00: written before the scan
    f.list = f.scan(2, 2, -1, 8, 0x18, 0xb8, 0xb8);  // 0x464eea
    // The thing of P[1].+0x70 (read at 0x464f14 and 0x464f54): its T.+6 then its T.+4.
    f.arg(f.thing_y(f.player_thing(0x464f14), 0x464f25), 0);  // 0x464f35
    f.arg(f.thing_x(f.player_thing(0x464f54), 0x464f62), 0);  // 0x464f6e
    f.arg(1, 2);
    f.arg(0x64, 0);
    f.arg(0, 0);
    f.trigger(5, 2, f.list, 1, 1);  // 0x464fe9
    f.args = 0;                                         // 0x464fff
    f.list = f.scan(2, 2, -1, 0x56, 0x5f, 0xb4, 0x87);  // 0x464fee
    f.arg(3, 2);
    f.arg(0x64, 0);
    f.arg(0, 0);
    f.trigger(5, 4, f.list, 0, 0);  // 0x465080
    // Then eight rectangles of owner 2, each grouped (0x465085 ... 0x4651b8).
    f.list = f.scan(2, 2, -1, 0x91, 0x7c, 0xa5, 0x87);  // 0x465085
    f.group(f.list);                                     // 0x4650aa
    f.list = f.scan(2, 2, -1, 0xae, 0x80, 0xb4, 0x86);  // 0x4650af
    f.group(f.list);                                     // 0x4650d7
    f.list = f.scan(2, 2, -1, 0xaf, 0x75, 0xb3, 0x7b);  // 0x4650dc
    f.group(f.list);                                     // 0x4650fe
    f.list = f.scan(2, 2, -1, 0x99, 0x62, 0xad, 0x78);  // 0x465103
    f.group(f.list);                                     // 0x465125
    f.list = f.scan(2, 2, -1, 0x6b, 0x7e, 0x70, 0x83);  // 0x46512a
    f.group(f.list);                                     // 0x46514c
    f.list = f.scan(2, 2, -1, 0x59, 0x75, 0x5e, 0x7e);  // 0x465151
    f.group(f.list);                                     // 0x465170
    f.list = f.scan(2, 2, -1, 0x56, 0x64, 0x67, 0x71);  // 0x465175
    f.group(f.list);                                     // 0x465194
    f.list = f.scan(2, 2, -1, 0x67, 0x5f, 0x75, 0x75);  // 0x465199
    f.group(f.list);                                     // 0x4651b8
}

// id 27 (side 3, mission 5), 0x4651c7-0x4654b4.
void case_27(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);  // 0x4651e5
    f.ai(3, 0, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    // Fourteen rectangles of owner 2, each grouped (0x465223 ... 0x465431).
    f.list = f.scan(2, 2, -1, 9, 1, 0x31, 0x12);  // 0x465223
    f.group(f.list);                                // 0x465242
    f.list = f.scan(2, 2, -1, 0x14, 0x1d, 0x27, 0x30);  // 0x465247
    f.group(f.list);                                      // 0x465266
    f.list = f.scan(2, 2, -1, 4, 0x1b, 6, 0x1d);  // 0x46526b
    f.group(f.list);                                 // 0x46528a
    f.list = f.scan(2, 2, -1, 0x66, 0x91, 0x68, 0x93);  // 0x46528f
    f.group(f.list);                                      // 0x4652b4
    f.list = f.scan(2, 2, -1, 0x9f, 0x6b, 0xa1, 0x6d);  // 0x4652b9
    f.group(f.list);                                      // 0x4652db
    f.list = f.scan(2, 2, -1, 8, 0x6b, 0xd, 0x73);  // 0x4652e0
    f.group(f.list);                                 // 0x4652ff
    f.list = f.scan(2, 2, -1, 0x71, 0x4a, 0x74, 0x52);  // 0x465304
    f.group(f.list);                                      // 0x465323
    f.list = f.scan(2, 2, -1, 0xaa, 0x4d, 0xb3, 0x55);  // 0x465328
    f.group(f.list);                                      // 0x46534a
    f.list = f.scan(2, 2, -1, 0x91, 0x44, 0x96, 0x48);  // 0x46534f
    f.group(f.list);                                      // 0x465371
    f.list = f.scan(2, 2, -1, 0x96, 0x40, 0x9b, 0x45);  // 0x465376
    f.group(f.list);                                      // 0x465398
    f.list = f.scan(2, 2, -1, 0xb3, 0x37, 0xb5, 0x39);  // 0x46539d
    f.group(f.list);                                      // 0x4653bf
    f.list = f.scan(2, 2, -1, 0x3f, 0x39, 0x44, 0x3f);  // 0x4653c4
    f.group(f.list);                                      // 0x4653e3
    f.list = f.scan(2, 2, -1, 0x93, 0x23, 0x9d, 0x29);  // 0x4653e8
    f.group(f.list);                                      // 0x46540a
    f.list = f.scan(2, 2, -1, 0xb8, 0x2b, 0xba, 0x2d);  // 0x46540f
    f.group(f.list);                                      // 0x465431
    f.list = f.scan(2, 0, 0xb, 0, 0, 0xbf, 0xbf);       // 0x465436
    f.flag_and_free_skip(0xa, 0x465466, {{0x200, 1}});  // 0x465460
}

// id 28 (side 3, mission 6), 0x4654b5-0x465ad5.
void case_28(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);  // 0x4654d3
    f.ai(3, 2, 1, 0);
    f.ai(4, 2, 1, 0);
    f.ai(5, 0, 1, 0);
    // Two rectangles of owner 2, each grouped. These and the later plain pairs keep the list in EAX: they
    // do not write [esp].
    f.group(f.scan(2, 2, -1, 0x60, 0x43, 0x61, 0x47));  // 0x46552e, grouped at 0x465533
    f.group(f.scan(2, 2, -1, 0x62, 0x43, 0x64, 0x45));  // 0x46554f, grouped at 0x465554
    // 0x465559-0x4655ec: the owner 2 and the owner 3 things of one rectangle, merged and grouped. A is
    // stored at 0x46558a, B at 0x46559c; a reversed copy of A goes to [esp + 0x34] and the copy of B is
    // linked after its last node.
    f.set_local(0x3c, f.scan(2, 2, -1, 0x5f, 0x40, 0x64, 0x41));  // 0x465570
    f.set_local(0x30, f.scan(2, 3, -1, 0x5f, 0x40, 0x64, 0x41));  // 0x465593
    f.copy_to(0x34, f.local(0x3c, 0x465598));
    const std::uint32_t merged_2_3 = f.local(0x34, 0x4655c8);
    f.link_after_last(merged_2_3, f.copy_list_esi(f.local(0x30, 0x4655c4), std::nullopt, 0x4655cc), 0x4655d5,
                      0x4655db, 0x4655e4);
    f.list = merged_2_3;  // 0x4655e9
    f.group(merged_2_3);  // 0x4655ec
    f.group(f.scan(2, 2, -1, 0x5d, 0x48, 0x5f, 0x49));  // 0x465608, grouped at 0x46560d
    f.group(f.scan(2, 3, -1, 0x64, 0x2b, 0x67, 0x2d));  // 0x46562c, grouped at 0x465631
    // 0x465636-0x4656cc: owner 3 and owner 4, the same shape.
    f.set_local(0x3c, f.scan(2, 3, -1, 0x64, 0x2f, 0x66, 0x33));  // 0x465650, stored at 0x46566a
    f.set_local(0x64, f.scan(2, 4, -1, 0x64, 0x2f, 0x66, 0x33));  // 0x465673, stored at 0x46567c
    f.copy_to(0x38, f.local(0x3c, 0x465678));
    const std::uint32_t merged_3_4 = f.local(0x38, 0x4656a8);
    f.link_after_last(merged_3_4, f.copy_list_esi(f.local(0x64, 0x4656a4), std::nullopt, 0x4656ac), 0x4656b5,
                      0x4656bb, 0x4656c4);
    f.list = merged_3_4;  // 0x4656c9
    f.group(merged_3_4);  // 0x4656cc
    // 0x4656d1-0x465767: owner 3 and owner 4 again.
    f.set_local(0x3c, f.scan(2, 3, -1, 0x67, 0x30, 0x69, 0x32));  // 0x4656eb, stored at 0x465705
    f.set_local(0x60, f.scan(2, 4, -1, 0x67, 0x30, 0x69, 0x32));  // 0x46570e, stored at 0x465717
    f.copy_to(0x40, f.local(0x3c, 0x465713));
    const std::uint32_t merged_3_4b = f.local(0x40, 0x465743);
    f.link_after_last(merged_3_4b, f.copy_list_esi(f.local(0x60, 0x46573f), std::nullopt, 0x465747), 0x465750,
                      0x465756, 0x46575f);
    f.list = merged_3_4b;  // 0x465764
    f.group(merged_3_4b);  // 0x465767
    f.group(f.scan(2, 3, -1, 0x6b, 0x2f, 0x6b, 0x33));  // 0x465786, grouped at 0x46578b
    f.group(f.scan(2, 4, -1, 0x67, 0x34, 0x69, 0x36));  // 0x4657aa, grouped at 0x4657af
    f.group(f.scan(2, 3, -1, 0x65, 0x38, 0x66, 0x3b));  // 0x4657ce, grouped at 0x4657d3
    // 0x4657d8-0x46586b: owner 3 and owner 4, with the copy of A kept in EDI (no local is written).
    f.set_local(0x44, f.scan(2, 3, -1, 0x67, 0x38, 0x68, 0x3b));  // 0x4657f2, stored at 0x46580c
    f.set_local(0x5c, f.scan(2, 4, -1, 0x67, 0x38, 0x68, 0x3b));  // 0x465815, stored at 0x46581e
    const std::uint32_t merged_3_4c = f.copy_head(f.local(0x44, 0x46581a), 0x46584d);
    f.link_after_last(merged_3_4c, f.copy_list_esi(f.local(0x5c, 0x465844), std::nullopt, 0x465848), 0x465851,
                      0x46585a, 0x465863);
    f.list = merged_3_4c;  // 0x465868
    f.group(merged_3_4c);  // 0x46586b
    f.group(f.scan(2, 4, -1, 0x62, 0x3c, 0x64, 0x3e));  // 0x46588a, grouped at 0x46588f
    f.group(f.scan(2, 3, -1, 0x66, 0x3c, 0x6a, 0x3d));  // 0x4658ae, grouped at 0x4658b3
    f.group(f.scan(2, 2, -1, 0x5a, 0x41, 0x5b, 0x45));  // 0x4658cf, grouped at 0x4658d4
    f.group(f.scan(2, 2, -1, 0x5c, 0x43, 0x5d, 0x47));  // 0x4658f0, grouped at 0x4658f5
    f.group(f.scan(2, 2, -1, 0x5e, 0x43, 0x5f, 0x47));  // 0x465911, grouped at 0x465916
    // 0x46591b-0x465ac7: every owner 2, 3 and 4 thing of the map in one list. A reversed copy of the
    // owner 3 list (head in ESI) gets the copy of the owner 2 list after its last node, then a reversed
    // copy of the owner 4 list (head in EBP) gets that whole list after its last node.
    f.set_local(0x68, f.scan(2, 2, -1, 0, 0, 0xbf, 0xbf));  // 0x465935, stored at 0x46594e
    const std::uint32_t owner_3 = f.scan(2, 3, -1, 0, 0, 0xbf, 0xbf);  // 0x46595b, kept in EDI at 0x465974
    f.set_local(0x58, f.scan(2, 4, -1, 0, 0, 0xbf, 0xbf));  // 0x46597f, stored at 0x465984
    const std::uint32_t copy_3 = f.copy_head(owner_3, 0x4659b7);
    f.link_after_last(copy_3, f.copy_list_esi(f.local(0x68, 0x4659ae), copy_3, 0x4659b2), 0x4659bb, 0x4659c4,
                      0x4659cd);
    f.list = copy_3;  // 0x4659d4
    const std::uint32_t copy_4 = f.copy_head(f.local(0x58, 0x4659d0), 0x4659fe);
    f.link_after_last(copy_4, f.list, 0x465a00, 0x465a09, 0x465a14);
    f.list = copy_4;  // 0x465a1c
    f.args = 0;       // 0x465a24
    f.arg(1, 2);      // 0x465a28
    f.arg(0x33, 0);
    f.arg(9, 0);
    f.arg(f.local_player(0x465a7d), 0);
    f.arg(2, 0);
    f.trigger(1, 2, f.list, 1, 0);  // 0x465ac7
}

// id 52 (side 3, mission 7), 0x4675f1-0x467ef7.
void case_52(ScriptFrame& f) {
    f.ai(0, 0, 1, 0);
    f.ai(2, 2, 1, 0);
    f.ai(3, 2, 0x11, 0);  // 0x467625
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    // Every owner 3 thing of the map, two flag operations each (0x4676ac and 0x4676cf).
    f.list = f.scan(2, 3, -1, 0, 0, 0xbf, 0xbf);  // 0x46766d
    f.flag_and_free({{0x100, 2}, {0x400, 1}});
    // 0x46770a-0x467817: a reversed copy of the scan is grouped; the scan itself stays in [esp] and
    // becomes the trigger's things.
    f.list = f.scan(2, 2, -1, 0xb6, 0x97, 0xbf, 0x9c);
    f.copy_to(0x48, f.list);
    f.group(f.local(0x48, 0x46773a));  // 0x467740
    f.args = 0;                                                     // 0x467761
    f.arg(f.thing_y(f.player_thing(0x467745), 0x467755), 0);         // 0x467765
    f.arg(f.thing_x(f.player_thing(0x467780), 0x467790), 0);         // 0x46779c
    f.arg(1, 2);                                                    // 0x4677ba
    f.arg(0x64, 0);
    f.arg(0, 0);
    f.trigger(5, 2, f.list, 1, 1);  // 0x467817
    // 0x46781c-0x467924: the same shape, the copy in [esp + 0x4c].
    f.list = f.scan(2, 2, -1, 0x90, 0xa8, 0x99, 0xbc);
    f.copy_to(0x4c, f.list);
    f.group(f.local(0x4c, 0x46786c));  // 0x467875
    f.args = 0;                             // 0x467881
    f.arg(1, 2);                            // 0x467885
    f.arg(0x17, 0);
    f.arg(1, 0);
    f.arg(f.local_player(0x4678da), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x467924
    // 0x467929-0x467a31: the same rectangle again, the copy in [esp + 0x50].
    f.list = f.scan(2, 2, -1, 0x90, 0xa8, 0x99, 0xbc);
    f.copy_to(0x50, f.list);
    f.group(f.local(0x50, 0x467979));  // 0x467982
    f.args = 0;                             // 0x46798e
    f.arg(1, 2);                            // 0x467992
    f.arg(0x11, 0);
    f.arg(1, 0);
    f.arg(f.local_player(0x4679e7), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x467a31
    // 0x467a36-0x467b3e: a third rectangle, the copy in [esp + 0x54].
    f.list = f.scan(2, 2, -1, 0x8a, 0x8f, 0x95, 0x91);
    f.copy_to(0x54, f.list);
    f.group(f.local(0x54, 0x467a86));  // 0x467a8f
    f.args = 0;                             // 0x467a9b
    f.arg(1, 2);                            // 0x467a9f
    f.arg(0xff, 0);
    f.arg(0xa, 0);
    f.arg(f.local_player(0x467af4), 0);
    f.arg(2, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x467b3e
    // Twenty-four rectangles of owner 2, each grouped (0x467b63 ... 0x467ee9).
    f.list = f.scan(2, 2, -1, 0xb5, 0x81, 0xbd, 0x88);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x73, 0x83, 0x87, 0x92);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x5e, 0xb0, 0x62, 0xb9);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x4f, 0x93, 0x5f, 0xa3);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x24, 0xb6, 0x2a, 0xbc);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x1b, 0xa6, 0x22, 0xb9);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x7, 0xaf, 0xf, 0xb8);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0xb, 0xa1, 0x15, 0xa7);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0, 0x8f, 0x1a, 0x98);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0xe, 0x70, 0x1a, 0x74);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 3, 0x67, 0xe, 0x6c);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 5, 0x56, 0x16, 0x5e);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0, 0x4c, 9, 0x54);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x3c, 0x7e, 0x4b, 0x80);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x8e, 0x5d, 0xa0, 0x66);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x93, 0x3d, 0xa5, 0x43);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x96, 0x32, 0x9f, 0x3b);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0xa4, 0x25, 0xad, 0x31);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x9c, 0x2a, 0xa1, 0x2b);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x86, 0x16, 0x8c, 0x1a);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x4f, 6, 0x56, 8);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0xf, 0x1a, 0x14, 0x25);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x17, 0x17, 0x1b, 0x19);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x22, 0x12, 0x2b, 0x14);
    f.group(f.list);
}

// id 70 (side 2, mission 8), 0x466aa5-0x46741b.
void case_70(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);  // 0x466ac3
    f.ai(3, 0, 1, 0);
    f.ai(4, 2, 1, 0);
    f.ai(5, 0, 1, 0);
    // Twelve rectangles of owner 2, each grouped (0x466b1b ... 0x466ccb).
    f.list = f.scan(2, 2, -1, 0x1d, 0, 0x49, 0xf);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x1d, 0x10, 0x31, 0x28);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x32, 0x10, 0x49, 0x28);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x64, 0x17, 0x6d, 0x21);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0xb1, 0xa4, 0xbf, 0xb1);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0xad, 0xb2, 0xb4, 0xbe);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x2a, 0x9c, 0x3a, 0xaa);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x2a, 0xab, 0x39, 0xb6);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x2a, 0xb6, 0x3c, 0xbf);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0xf, 0x38, 0x1d, 0x47);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x4b, 0x3b, 0x5d, 0x4b);
    f.group(f.list);
    f.list = f.scan(2, 2, -1, 0x26, 0x35, 0x47, 0x41);
    f.group(f.list);
    // Subtypes 0x10 .. 0x13 of owner 2 in one rectangle, each flagged 0x200 (0x466cf8 ... 0x466e54).
    f.list = f.scan(2, 2, 0x10, 0x74, 0x91, 0x9c, 0xbe);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x11, 0x74, 0x91, 0x9c, 0xbe);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x12, 0x74, 0x91, 0x9c, 0xbe);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x13, 0x74, 0x91, 0x9c, 0xbe);
    f.flag_and_free({{0x200, 1}});
    // Any subtype in a strip of the map (0x466ec2).
    f.list = f.scan(2, 2, -1, 0, 0x98, 0x2a, 0xbf);
    f.flag_and_free({{0x200, 1}});
    // Subtypes 0x10 .. 0x13 in two more rectangles (0x466f2a ... 0x4673ba).
    f.list = f.scan(2, 2, 0x10, 0, 0, 0x1c, 0x35);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x11, 0, 0, 0x1c, 0x35);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x12, 0, 0, 0x1c, 0x35);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x13, 0, 0, 0x1c, 0x35);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x10, 0x4a, 0, 0x62, 0x36);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x11, 0x4a, 0, 0x62, 0x36);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x12, 0x4a, 0, 0x62, 0x36);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x13, 0x4a, 0, 0x62, 0x36);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x10, 0x1c, 0x29, 0x4b, 0x35);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x11, 0x1c, 0x29, 0x4b, 0x35);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x12, 0x1c, 0x29, 0x4b, 0x35);
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 2, 0x13, 0x1c, 0x29, 0x4b, 0x35);
    f.flag_and_free({{0x200, 1}});
}

// id 56 (side 2, mission 7), 0x466812-0x466aa4.
void case_56(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 4, 1, 1);  // 0x466833
    f.ai(3, 4, 1, 1);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    // Every owner 3 thing of the map (0x466891, stored at 0x4668a4).
    f.list = f.scan(2, 3, -1, 0, 0, 0xbf, 0xbf);
    // The first thing of type 6 with owner 0 at (1, 7) with subtype 8, else subtype 0xc, else 0xd, else 0.
    std::uint32_t marker = f.scan(6, 0, 8, 1, 7, 1, 7);       // 0x4668b1
    if (marker == 0) marker = f.scan(6, 0, 0xc, 1, 7, 1, 7);  // 0x4668d3
    if (marker == 0) marker = f.scan(6, 0, 0xd, 1, 7, 1, 7);  // 0x4668f5
    f.args = 0;            // 0x466903
    f.arg(1, 2);           // 0x46690c
    f.arg(marker, 1);      // 0x466927
    f.trigger(6, 2, f.list, 1, 1);  // 0x466951
    // Three rectangles of owner 2, each flagged 0x400 (0x46696d, 0x4669d8, 0x466a43).
    f.list = f.scan(2, 2, -1, 0x45, 3, 0x49, 4);
    f.flag_and_free({{0x400, 1}});
    f.list = f.scan(2, 2, -1, 0x34, 5, 0x36, 5);
    f.flag_and_free({{0x400, 1}});
    f.list = f.scan(2, 2, -1, 0x4a, 1, 0x4e, 1);
    f.flag_and_free({{0x400, 1}});
}

// id 63 (side 3, mission 8), 0x467ef8-0x46816e.
void case_63(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 4, 1, 1);  // 0x467f19
    f.ai(3, 0, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 2, -1, 0x92, 4, 0x99, 4);  // 0x467f71
    f.args = 0;
    f.arg(1, 2);  // 0x467f89
    f.arg(0xff, 0);
    f.arg(2, 0);
    f.arg(f.local_player(0x467fd7), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x468021
    f.list = f.scan(2, 2, -1, 0xa8, 5, 0xac, 5);  // 0x468040
    f.args = 0;
    f.arg(1, 2);  // 0x468058
    f.arg(0xff, 0);
    f.arg(4, 0);
    f.arg(f.local_player(0x4680a6), 0);
    f.arg(1, 0);
    f.trigger(1, 2, f.list, 1, 1);  // 0x4680f0
    // 0x46810f: the loop frees each node's successor and walks on over the freed block.
    f.list = f.scan(2, 2, -1, 0x9b, 7, 0x9c, 9);
    f.flag_and_free_next(0x200, 1, 0x46815a);
}

// id 72 (side 2, mission 9), 0x46741c-0x4675f0.
void case_72(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 3, 1, 1);
    f.ai(3, 4, 0x10, 1);  // 0x467456
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 3, -1, 0, 0, 0xbf, 0xbf);  // 0x46749e
    f.flag_and_free({{0x100, 1}});
    f.list = f.scan(2, 0, 4, 0, 0, 0xbf, 0xbf);   // 0x46750c
    f.flag_and_free({{0x200, 1}});
    f.list = f.scan(2, 3, -1, 0x3a, 0x9b, 0x3f, 0xa1);  // 0x467580
    f.group(f.list);                                     // 0x467588
    f.list = f.scan(2, 3, -1, 0x4a, 0xac, 0x53, 0xb2);  // 0x4675ad
    f.group(f.list);                                     // 0x4675b5
    f.list = f.scan(2, 3, -1, 0x3b, 0xb2, 0x4c, 0xbb);  // 0x4675da
    f.group(f.list);                                     // 0x4675e2
}

// id 73 (side 3, mission 9), 0x46816f-0x4682d1.
void case_73(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 6, 1, 1);
    f.ai(3, 5, 1, 1);
    f.ai(4, 4, 1, 1);  // 0x4681b9
    f.ai(5, 0, 1, 0);
    f.list = f.scan(2, 2, -1, 0xe, 0x46, 0x1f, 0x6a);  // 0x4681e8
    f.flag_and_free({{0x400, 1}});
    f.list = f.scan(2, 2, -1, 0x13, 0xaf, 0x21, 0xbe);  // 0x468259
    f.flag_and_free({{0x2000, 1}, {0x400, 1}});          // 0x468295 and 0x4682b8
}

// ids 55, 61, 66 (side 0, missions 7, 8, 9): AI blocks only.
void case_55(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 4, 1, 1);  // 0x465af7
    f.ai(3, 4, 1, 1);
    f.ai(4, 4, 1, 1);
    f.ai(5, 0, 1, 0);
}

void case_61(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);  // 0x465b60
    f.ai(3, 2, 1, 0);
    f.ai(4, 2, 1, 0);
    f.ai(5, 0, 1, 0);
}

void case_66(ScriptFrame& f) {
    f.ai(0, 1, 1, 0);
    f.ai(2, 2, 1, 0);  // 0x465bcc
    f.ai(3, 2, 1, 0);
    f.ai(4, 0, 1, 0);
    f.ai(5, 0, 1, 0);
}

}  // namespace

bool run_script_case(ScriptFrame& frame, std::uint32_t target) {
    switch (target) {
    case 0x4606da: case_1(frame); return true;
    case 0x460a73: case_2(frame); return true;
    case 0x460d8f: case_3(frame); return true;
    case 0x46113d: case_4(frame); return true;
    case 0x4614b6: case_5(frame); return true;
    case 0x46183d: case_6(frame); return true;
    case 0x461a34: case_7(frame); return true;
    case 0x461bd4: case_8(frame); return true;
    case 0x461f8e: case_9(frame); return true;
    case 0x4628f0: case_10(frame); return true;
    case 0x462b1f: case_11(frame); return true;
    case 0x462e40: case_12(frame); return true;
    case 0x46301b: case_13(frame); return true;
    case 0x4632d6: case_14(frame); return true;
    case 0x465c17: case_59(frame); return true;
    case 0x465ccf: case_64(frame); return true;
    case 0x465f32: case_75(frame); return true;
    case 0x4636c7: case_15(frame); return true;
    case 0x463b3e: case_16(frame); return true;
    case 0x463bd1: case_17(frame); return true;
    case 0x463e44: case_18(frame); return true;
    case 0x46403f: case_19(frame); return true;
    case 0x46411a: case_20(frame); return true;
    case 0x464507: case_21(frame); return true;
    case 0x46471d: case_22(frame); return true;
    case 0x4649b3: case_23(frame); return true;
    case 0x464ad0: case_24(frame); return true;
    case 0x464c7b: case_25(frame); return true;
    case 0x464da7: case_26(frame); return true;
    case 0x4651c7: case_27(frame); return true;
    case 0x4654b5: case_28(frame); return true;
    case 0x466812: case_56(frame); return true;
    case 0x466aa5: case_70(frame); return true;
    case 0x4675f1: case_52(frame); return true;
    case 0x46741c: case_72(frame); return true;
    case 0x467ef8: case_63(frame); return true;
    case 0x46816f: case_73(frame); return true;
    case 0x465ad6: case_55(frame); return true;
    case 0x465b42: case_61(frame); return true;
    case 0x465bae: case_66(frame); return true;
    default: return false;
    }
}

}  // namespace ww1
