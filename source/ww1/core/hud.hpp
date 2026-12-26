#pragma once

namespace ww1 {
class Memory;
void close_commands(Memory&);
bool build_command_row(Memory&);
unsigned command_member(Memory&);
unsigned hire_cost(const Memory&, unsigned id);
unsigned panel_damage_rating(const Memory&, unsigned id, bool ranged);
unsigned panel_armor_rating(const Memory&, unsigned id);

// 0x457f40, no arguments, plain RET. Reads the signed pointer position.
void update_panel_hint(Memory& memory);
}
