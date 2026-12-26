#pragma once
#include "sdl3/engine.hpp"
#include "sdl3/enhanced/enhanced_hud.hpp"
#include "sdl3/enhanced/enhanced_action_layout.hpp"
#include "sdl3/enhanced/enhanced_i18n.hpp"
#include "core/resources.hpp"

namespace ww2 {
// Shared render/input layout for the Enhanced front end.
struct EnhancedUI {
    struct Button {
        int x, y, w, h, action, source_x, source_y;
        std::string label;
        bool enabled = true;
        bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    };
    static constexpr int max_influence = 5000;
    // The main menu's language button (not one of the game's actions).
    static constexpr int language_action = -2;
    // The game's text for a RES.000 entry, in the language in use (UTF-8).
    // From the file: res0_string() hands back what the game's layout shows.
    static std::string game_text(const WarWindEngine& e, int32_t id) {
        return id < 0 ? std::string{}
                      : enhanced::game_text(static_cast<uint32_t>(id), load_res0_string(e.data_dir, static_cast<uint32_t>(id)));
    }
    static bool is_hero(const MovementWorld& world, int unit) {
        return world.entities.category(unit) == 1 &&
            world.is_hero_type_45a810(world.entities.type(unit), world.entity_faction(unit));
    }
    static int portrait_unit(const MovementWorld& world, const std::vector<int32_t>& selected) {
        for (int unit : selected) {
            if (is_hero(world, unit)) return unit;
        }
        return selected.empty() ? 0 : selected.front();
    }
    static bool inventory_enabled(const MovementWorld& world, const std::vector<int32_t>& selected, int slot) {
        return selected.size() == 1 && world.entities.category(selected.front()) == 1 &&
            world.entities.int32(selected.front(), 0x4a) == world.local_player &&
            slot < 2 && slot < world.cargo_slot_count(selected.front());
    }
    struct InventoryTarget { int unit; int slot; int item; bool drop; };
    struct InventoryState {
        std::optional<InventoryTarget> target;
        int dropping_item = 0;
    };
    struct State {
        InventoryState inventory;
        int action_page = 0;
        bool group_move = false;
        bool attack_ground = false;
    };

    static int targeted_inventory_item(const WarWindEngine& e, const InventoryState& items) {
        if (!e.world || !items.target) return 0;
        const auto& world = *e.world;
        const auto& target = *items.target;
        const auto selected = world.selected_entities();
        if (!inventory_enabled(world, selected, target.slot) || selected.front() != target.unit ||
            !stance_available(world, target.unit) || world.entities.category(target.item) != 7 ||
            world.entities.int32(target.unit, 0xba + 4 * target.slot) != target.item) return 0;
        return target.item;
    }
    static bool stance_available(const MovementWorld& world, int unit) {
        const int category = world.entities.category(unit);
        const int mode = world.entities.mode(unit);
        return (category == 1 || category == 2) && world.entities.int32(unit, 0x4a) == world.local_player &&
            world.entities.int32(unit, 0xca) > 0 && mode != 6 && mode != 7 &&
            (world.entities.flags(unit) & 0x20) == 0 && (world.entities.int32(unit, 0x14e) & 0x40000) == 0;
    }
    static uint32_t action_mask(MovementWorld& world) {
        auto saved = world.command_bar;
        const uint32_t mask = world.open_command_ring_for_select(world.selection.head)
            ? world.command_bar.ring_mask : 0;
        world.command_bar = std::move(saved);
        return mask;
    }
    struct HeroAbility {
        int hero;
        int message;
        int frame;
        int label;
        int cost;
        bool active;
    };
    static std::array<std::optional<HeroAbility>, 4> hero_abilities(const MovementWorld& world) {
        std::array<std::optional<HeroAbility>, 4> buttons;
        const auto selection = world.selected_entities();
        const int hero = portrait_unit(world, selection);
        if (!hero || !is_hero(world, hero) || !stance_available(world, hero)) return buttons;

        const int capabilities = world.tables.executable.int32(0x4bc564 + 184 * world.entities.type(hero));
        if (capabilities == -1) return buttons;
        constexpr std::array<int, 4> indices{1, 3, 2, 0};
        constexpr std::array<int, 4> labels{0xd9, 0xd8, 0xd7, 0xd6};
        const int side = world.local_player;
        const auto flags = static_cast<uint32_t>(world.player_flags(side));
        const bool tutorial_lock = (flags & 2) != 0 && world.session_mode == 0 && world.mission_index < 2;
        if (tutorial_lock) return buttons;
        const bool waives_shortfall = side == 0 || (world.side_flags(side) & 2) != 0;
        const int influence = world.player_i32(side, 0x326);
        size_t slot = 0;
        for (size_t song = 0; song < indices.size(); ++song) {
            const int index = indices[song];
            const uint32_t bit = 1u << (28 + index);
            const int cost = index == 2 ? 1250 : 2500;
            if (!(static_cast<uint32_t>(capabilities) & bit) || (!waives_shortfall && influence < cost)) continue;
            buttons[slot++] = HeroAbility{hero, 0x6a + index, 7 + 2 * static_cast<int>(song),
                                          labels[song], cost, (flags & bit) != 0};
        }
        return buttons;
    }
    static int unit_action_id(int page, int slot, uint32_t mask,
                              const std::array<std::optional<HeroAbility>, 4>& abilities) {
        if (page == 0) {
            if (slot == 6 && abilities[0] && !(mask & (1u << 22))) return enhanced_action_id(0, 12, mask); // G
            if (slot == 10 && abilities[1] && !(mask & (1u << 18))) return 19; // K
        } else if (page == 1) {
            if (slot == 8 && abilities[1] && (mask & (1u << 18))) return 19; // I
            if (slot == 11 && abilities[0] && (mask & (1u << 22))) return enhanced_action_id(0, 12, mask); // L
        }
        return enhanced_action_id(page, slot, mask);
    }
    static bool unload_targeting(const WarWindEngine& e) {
        if (!e.world || e.armed_command != WarWindEngine::ArmedCommand::target()) return false;
        const auto& w = *e.world;
        return (w.possession_marker & 0xffff) == 6 &&
               (w.hud_order_mode == 0x10 || w.hud_order_mode == 0xe1);
    }
    static bool construction_targeting(const WarWindEngine& e) {
        if (!e.world || !e.world->selection.head || e.armed_command != WarWindEngine::ArmedCommand::target()) return false;
        const auto& w = *e.world;
        return w.command_bar.targeting_placement && !w.command_bar.targeting_line &&
               (e.show_build_submenu || (w.possession_marker & 0xffff) == 20);
    }
    static bool minimap_targeting(const WarWindEngine& e) {
        if (!e.world || !e.world->selection.head || !e.keyboard.hud_visible) return false;
        const auto& world = *e.world;
        using Kind = WarWindEngine::ArmedCommandKind;
        if (e.pending_build_type || e.armed_command.kind == Kind::Attack ||
            e.armed_command.kind == Kind::Patrol) return true;
        if (e.armed_command.kind != Kind::CommandBarTarget || world.command_bar.targeting_line) return false;

        switch (world.possession_marker & 0xffff) {
        case 6:  // Drop or unload
        case 7:  // Explore direction
        case 8:  // Harvest
        case 11: // Attack
        case 12: // Move, group move, or burrow
        case 14: // Burnable terrain
        case 20: case 21: case 22: case 23: case 24: case 25: case 26: // Point placement
            return true;
        case 15: // Abilities whose cursor targets ground
            return world.hud_order_mode == 0x31 || world.hud_order_mode == 0x35;
        default:
            return false;
        }
    }
    static bool command_available(int id, uint32_t mask) {
        return id >= 0 && id < 28 && (mask & (1u << id)) != 0;
    }
    struct BuildingAction {
        SubmenuRecord record;
        SubmenuHit hit;
        int label;
    };
    static constexpr int32_t building_action_bank = static_cast<int32_t>(0x800102b5u);
    static std::vector<BuildingAction> building_actions(MovementWorld& world) {
        auto& records = world.command_bar.panel_records;
        const auto saved = records;
        records.fill({});
        const auto draws = world.refresh_building_action_records(world.selection.head);
        std::vector<BuildingAction> actions;
        for (const auto& draw : draws) {
            if (!draw.opaque || draw.resource != building_action_bank) continue;
            const auto hit = MovementWorld::building_action_hit(draw.x, draw.y);
            if (!hit || hit->slot < 0 || static_cast<size_t>(hit->slot) >= records.size()) continue;
            const auto& record = records[static_cast<size_t>(hit->slot)];
            if (!record.kind || record.frame != draw.frame ||
                std::any_of(actions.begin(), actions.end(), [&](const auto& action) { return action.hit.slot == hit->slot; })) continue;
            const int label = record.frame + 0x2b + (hit->column == 2 && record.frame >= 34 && record.frame <= 36 ? 22 : 0);
            actions.push_back({record, *hit, label});
        }
        records = saved;
        return actions;
    }
    struct ActionGrid {
        bool submenu;
        uint32_t mask = 0;
        std::array<std::optional<HeroAbility>, 4> abilities{};
        int pages = 1;
        int page = 0;
        bool building = false;
        std::vector<BuildingAction> production{};

        bool pager_visible(int selection_head) const {
            return selection_head != 0 && (pages > 1 || (!submenu && !building));
        }
        const BuildingAction* production_at(int slot) const {
            const auto index = static_cast<size_t>(page * 16 + slot);
            return index < production.size() ? &production[index] : nullptr;
        }
    };
    static ActionGrid action_grid(WarWindEngine& e, State& state) {
        ActionGrid grid{e.show_build_submenu || e.show_spell_submenu};
        grid.building = e.world->entities.category(e.world->selection.head) == 3;
        if (grid.building) {
            grid.submenu = false;
            grid.production = building_actions(*e.world);
            grid.pages = std::max(1, static_cast<int>((grid.production.size() + 15) / 16));
        } else if (grid.submenu) {
            for (size_t i = e.submenu_icons.size(); i > 16; --i) {
                if (e.submenu_icons[i - 1].affordable) {
                    grid.pages = static_cast<int>((i - 1) / 16) + 1;
                    break;
                }
            }
        } else {
            grid.mask = action_mask(*e.world);
            grid.abilities = hero_abilities(*e.world);
            for (int slot = 0; slot < 16; ++slot) {
                if (command_available(unit_action_id(1, slot, grid.mask, grid.abilities), grid.mask)) {
                    grid.pages = 2;
                    break;
                }
            }
        }
        grid.page = std::clamp(state.action_page, 0, grid.pages - 1);
        state.action_page = grid.page;
        return grid;
    }
    struct HudTooltip {
        EnhancedHud::Region anchor;
        std::string title;
        std::string detail;
    };
    struct InfoSkill {
        int kind;
        int level;
        EnhancedHud::Region area;
    };
    static std::vector<InfoSkill> info_skills(const MovementWorld& world, const std::vector<int32_t>& selected,
                                             const EnhancedHud::Region& info) {
        if (selected.size() != 1 || world.entities.category(selected.front()) != 1 ||
            world.entities.int32(selected.front(), 0x4a) != world.local_player) return {};
        std::vector<InfoSkill> skills;
        int y = info.y + 17;
        for (const auto& [kind, level] : world.unit_hud_skills(selected.front())) {
            if (level < 0 || level > 255 || ((kind == 5 || kind == 9) && level == 0)) continue;
            skills.push_back({kind, level, {info.x + 124, y, info.width - 128, 17, 0, 0, 0}});
            y += 17;
        }
        return skills;
    }
    static std::string skill_description(int kind, int level) {
        switch (kind) {
        case 0:
            if (level >= 3) return enhanced::tr("Can pacify and tame wild animals.");
            if (level == 2) return enhanced::tr("Can pacify wild animals.");
            return enhanced::tr("Wild animals leave this unit alone unless provoked.");
        case 1: return enhanced::tr("Can place or throw carried bombs, depending on the unit.");
        case 2: return enhanced::tr("Determines which buildings the unit can build.");
        case 3: return enhanced::tr("Determines which vehicles and field structures the unit can build.");
        case 4: return enhanced::tr("Increases damage against buildings, vehicles, and other structures.");
        case 5:
            if (level >= 4) return enhanced::tr("Signals hidden units and traps nearby with a sound.");
            if (level == 3) return enhanced::tr("Reveals land mines, armed explosives, and concealed units.");
            if (level == 2) return enhanced::tr("Reveals armed mines and bombs as well as concealed units.");
            return enhanced::tr("Detects units with comparable or lower Stealth within sight.");
        case 8: return enhanced::tr("Reduces the cost of recruiting eligible units with Persuade.");
        case 9:
            switch (level) {
            case 1: return enhanced::tr("Masked. Hidden from enemy minimaps.");
            case 2: return enhanced::tr("Disguised. Appears to enemies as a townsperson.");
            case 3: return enhanced::tr("Hidden. Appears translucent and stays off enemy minimaps.");
            case 4: return enhanced::tr("Invisible to enemies until revealed.");
            case 5: return enhanced::tr("Morph. Can disguise itself as part of the terrain.");
            default: return enhanced::tr("Makes the unit harder for enemies to detect.");
            }
        case 11: return enhanced::tr("Warns of hidden units and traps nearby.");
        default: return {};
        }
    }
    static std::optional<HudTooltip> hud_tooltip(WarWindEngine& e, const EnhancedHud& hud, State& state) {
        auto& world = *e.world;
        const auto [x, y] = e.mouse_pos;
        const auto inventory = hud.inventory();
        const auto selected = world.selected_entities();
        const auto info = hud.details();
        if (info.contains(x, y)) {
            for (const auto& skill : info_skills(world, selected, info)) {
                if (!skill.area.contains(x, y)) continue;
                const auto title = skill.kind == 8 ? enhanced::tr("Persuasion Skill")
                                                   : game_text(e, 0x6e8 + skill.kind);
                if (skill.kind == 1 && skill.level > 0)
                    return HudTooltip{info, title, skill_description(skill.kind, skill.level)};
                const std::string level = std::to_string(skill.level);
                // TRANSLATORS: {0} is the skill level, {1} what the skill does.
                std::string detail = skill.level > 0
                    ? enhanced::trf("Level {0}. {1}", level, skill_description(skill.kind, skill.level))
                    // TRANSLATORS: {0} is the skill level (0).
                    : enhanced::trf("Level {0}. Requires training to use.", level);
                return HudTooltip{info, title, std::move(detail)};
            }
            return std::nullopt;
        }
        if (inventory.contains(x, y)) {
            const int slot = (x - inventory.x) / EnhancedHud::inventory_cell +
                2 * ((y - inventory.y) / EnhancedHud::inventory_cell);
            if (!inventory_enabled(world, selected, slot)) return std::nullopt;
            const int item = world.entities.int32(selected.front(), 0xba + 4 * slot);
            if (!item || world.entities.category(item) != 7) return std::nullopt;
            const int type = world.entities.type(item);
            std::string name = type >= 0 && type <= 28 ? game_text(e, 0xda + type) : std::string{};
            if (name.empty()) name = enhanced::tr("Item");
            std::string detail;
            // Short descriptions from the original item help (RES.000, 0x613–0x61b).
            switch (type) {
            case 1: detail = enhanced::tr("Restores 10 to 40 health per use."); break;
            case 4: detail = enhanced::tr("Damages nearby units."); break;
            case 6: detail = enhanced::tr("Damages and freezes nearby units."); break;
            case 7: detail = enhanced::tr("Clears nearby vegetation."); break;
            case 8: detail = enhanced::tr("Adds 1 armor while carried."); break;
            case 10: detail = enhanced::tr("Reduces supply usage."); break;
            case 11: detail = enhanced::tr("Obscures an area of the map."); break;
            case 12: detail = enhanced::tr("Teleports up to six spaces across obstacles."); break;
            case 13: detail = enhanced::tr("Improves construction and deconstruction for skilled units."); break;
            case 14: detail = enhanced::trf("Amount: {0}", std::to_string(world.entities.int32(item, 0x62))); break;
            }
            return HudTooltip{inventory, std::move(name), std::move(detail)};
        }

        const auto grid = hud.action_grid();
        const bool over_toggle = hud.group_move_toggle().contains(x, y);
        if (!over_toggle && !grid.contains(x, y)) return std::nullopt;
        const auto actions = action_grid(e, state);
        if (over_toggle) {
            if (actions.building || !actions.pager_visible(world.selection.head)) return std::nullopt;
            return HudTooltip{grid, state.group_move ? enhanced::tr("Group Move on") : enhanced::tr("Group Move off"),
                              enhanced::tr("Use formation movement for Move orders.")};
        }
        const int slot = (x - grid.x) / EnhancedHud::action_cell + 4 * ((y - grid.y) / EnhancedHud::action_cell);
        if (actions.building) {
            if (const auto* action = actions.production_at(slot))
                return HudTooltip{grid, game_text(e, action->label), {}};
            return std::nullopt;
        }
        const auto& [submenu, mask, abilities, pages, page, building, production] = actions;
        if (submenu) {
            const size_t index = static_cast<size_t>(page * 16 + slot);
            if (index < e.submenu_icons.size() && e.submenu_icons[index].affordable)
                return HudTooltip{grid, enhanced_i18n::shown(e.submenu_icons[index].label), {}};
            return std::nullopt;
        }
        if (page == 0 && slot >= 12 && abilities[slot - 12]) {
            const auto& ability = *abilities[slot - 12];
            // TRANSLATORS: {0} is an amount of Influence.
            return HudTooltip{grid, game_text(e, ability.label), enhanced::trf("Cost: {0} Influence", std::to_string(ability.cost))};
        }
        const int id = unit_action_id(page, slot, mask, abilities);
        if (id == 1 && (mask & (1u << id)))
            return HudTooltip{grid, enhanced::tr("Attack"), enhanced::tr("Attack an enemy or attack-move to a location.")};
        if (command_available(id, mask))
            return HudTooltip{grid, game_text(e, 0x66 + id), {}};
        if (id >= 28 && id <= 31 && std::any_of(selected.begin(), selected.end(), [&](int unit) {
            return stance_available(world, unit);
        })) return HudTooltip{grid, game_text(e, 0xc1 + id - 28), {}};
        return std::nullopt;
    }
    static int battlefield_hit(const WarWindEngine& e, int x, int y) {
        for (auto it = e.drawn_hits.rbegin(); it != e.drawn_hits.rend(); ++it)
            if (x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h) return it->id;
        return 0;
    }
    static bool main_menu(const WarWindEngine& e) {
        return e.screen == WarWindEngine::Screen::MainMenu && !e.options_handler && !e.tutorial_handler &&
            !e.credits_handler;
    }
    static bool campaign(const WarWindEngine& e) {
        return e.screen == WarWindEngine::Screen::Campaign && !e.tutorial_handler && !e.credits_handler &&
            (!e.options_handler || (e.options_handler->mode == 3 && !e.options_handler->panel_open && !e.options_handler->confirm));
    }
    static bool campaign_shell(const WarWindEngine& e) {
        return e.screen == WarWindEngine::Screen::Campaign && !e.tutorial_handler && !e.credits_handler &&
            (!e.options_handler || e.options_handler->mode == 3);
    }
    static bool menu_background(const WarWindEngine& e) { return main_menu(e) || campaign_shell(e); }
    static bool menu(const WarWindEngine& e) {
        return menu_background(e) && e.active_overlay == WarWindEngine::Overlay::none();
    }
    // The campaign screen's buttons: the game's hints, translated.
    static std::string campaign_label(const WarWindEngine::RectHit& hit) {
        switch (hit.action) {
        case 1: return enhanced::tr("Load saved game");
        case 2: return enhanced::tr("Load tutorial");
        case 4: return enhanced::tr("Initial briefing");
        case 5: return enhanced::tr("Earned cinematics");
        case 10: return enhanced::tr("Sound options");
        case 14: return enhanced::tr("Game options");
        case 15: return enhanced::tr("Quit game");
        case 18: return enhanced::tr("Main menu");
        case 21: return enhanced::tr("Credits");
        case 0: return enhanced::tr("Start game");
        default: return enhanced::as_utf8(hit.hint);
        }
    }
    static std::vector<Button> buttons(const WarWindEngine& e, int width) {
        std::vector<Button> out;
        if (main_menu(e)) {
            static const std::array<const char*, 11> labels{{enhanced::N_("Multiplayer"), enhanced::N_("Overlords"),
                enhanced::N_("S.U.N."), enhanced::N_("Descendants"), enhanced::N_("Marines"), enhanced::N_("Opening cinematic"),
                enhanced::N_("Credits"), enhanced::N_("Load saved game"), enhanced::N_("Quit game"),
                enhanced::N_("Scenario editor"), enhanced::N_("Tutorial")}};
            constexpr std::array<int, 4> factions{1, 4, 3, 2};
            int card_width = (width - 80) / 4;
            for (int i = 0; i < 4; ++i) for (const auto& hit : e.menu_regions) if (hit.action == factions[i])
                out.push_back({16 + i * (card_width + 16), 100, card_width, 176, hit.action,
                    (hit.l + hit.r) / 2, (hit.t + hit.b) / 2, enhanced::tr(labels[hit.action])});
            constexpr std::array<int, 7> actions{7, 10, 5, 6, 0, 9, 8};
            for (size_t i = 0; i < actions.size(); ++i) for (const auto& hit : e.menu_regions) if (hit.action == actions[i])
                out.push_back({16 + static_cast<int>(i % 4) * (card_width + 16), 316 + static_cast<int>(i / 4) * 64,
                    card_width, 48, hit.action, (hit.l + hit.r) / 2, (hit.t + hit.b) / 2,
                    enhanced::tr(labels[hit.action]), hit.action != 0 && hit.action != 9});
            // Enhanced only, in the free place after them: the language
            // (no original control; EnhancedControls handles it).
            if (enhanced_i18n::available().size() > 1) {
                // TRANSLATORS: the menu button that changes the language; {0} is the language's own name.
                out.push_back({16 + 3 * (card_width + 16), 316 + 64, card_width, 48, language_action, -1000, -1000,
                    enhanced::trf("Language: {0}", enhanced_i18n::native_name(enhanced_i18n::current()))});
            }
        } else if (campaign_shell(e)) {
            int side = std::min(164, (width - 336) / 2 - 32);
            for (const auto& hit : e.camp_regions) {
                Button b{0, 0, side, 56, hit.action, (hit.l + hit.r) / 2, (hit.t + hit.b) / 2, campaign_label(hit)};
                switch (hit.action) {
                case 4: b.x = 16; b.y = 100; break;
                case 2: b.x = 16; b.y = 180; break;
                case 1: b.x = 16; b.y = 260; break;
                case 18: b.x = 16; b.y = 340; break;
                case 14: b.x = width - 16 - side; b.y = 100; break;
                case 10: b.x = width - 16 - side; b.y = 180; break;
                case 5: b.x = width - 16 - side; b.y = 260; break;
                case 21: b.x = width - 16 - side; b.y = 340; break;
                case 0: b.x = width - 16 - side; b.y = 420; b.h = 40;
                    if (e.options_handler && e.options_handler->panel_open) b.label = enhanced::tr("Apply options");
                    break;
                case 15: b.x = 16; b.y = 420; b.h = 40; break;
                // The briefing scroll IDs 0x1f/0x20 have no buttons: the box
                // scrolls with the wheel and its scrollbar (Briefing below).
                default: continue;
                }
                out.push_back(std::move(b));
            }
        }
        return out;
    }
    // The campaign briefing box: 21 lines of 12 pixels, scrolled with the
    // wheel or the scrollbar inside its right edge. The first line shown is
    // the game's own (OptionsScreen::briefing_first, or camp_scroll before
    // the options screen opens).
    struct Briefing {
        static constexpr int top = 100, height = 296;
        // Rows 12 pixels apart (the game font's lines); CJK text, taller, 16.
        static int row_height() { return enhanced_i18n::cjk_language() ? 16 : 12; }
        static int rows() { return 252 / row_height(); }
        int x = 0, width = 0;
        explicit Briefing(int screen_width) {
            x = std::min(164, (screen_width - 336) / 2 - 32) + 32;
            width = screen_width - x * 2;
        }
        bool contains(int px, int py) const { return px >= x && px < x + width && py >= top && py < top + height; }
        int text_width() const { return width - 44; }
        // The scrollbar track and, for `lines` lines from `first`, its thumb (top, height).
        int track_x() const { return x + width - 18; }
        static constexpr int track_y = top + 8, track_w = 8, track_h = height - 16;
        bool on_track(int px, int py) const {
            return px >= track_x() - 4 && px < track_x() + track_w + 4 && py >= track_y && py < track_y + track_h;
        }
        static std::pair<int, int> thumb(int lines, int first) {
            const int h = std::max(24, track_h * rows() / std::max(rows(), lines));
            const int range = std::max(1, lines - rows());
            return {track_y + (track_h - h) * std::clamp(first, 0, range) / range, h};
        }
        static int max_first(int lines) { return std::max(0, lines - rows()); }
    };
    static std::vector<std::string> briefing_lines(WarWindEngine& e, int width) {
        const int script = e.options_handler ? e.options_handler->script : e.camp_level_number;
        return enhanced_i18n::wrap(e, game_text(e, 0x4b0 + script), Briefing(width).text_width(), e.font_normal);
    }
    static int briefing_first(const WarWindEngine& e) {
        return e.options_handler ? e.options_handler->briefing_first : e.camp_scroll;
    }
    static void set_briefing_first(WarWindEngine& e, int first, int lines) {
        first = std::clamp(first, 0, Briefing::max_first(lines));
        if (e.options_handler) e.options_handler->briefing_first = first;
        else e.camp_scroll = first;
    }
    static std::pair<int, int> pointer(const WarWindEngine& e, int width, int x, int y) {
        if (e.options_handler && e.options_handler->confirm) return {x - (width - 640) / 2, y};
        for (const auto& b : buttons(e, width)) if (b.enabled && b.contains(x, y)) return {b.source_x, b.source_y};
        if (campaign_shell(e) && e.options_handler && e.options_handler->panel_open &&
            x >= (width - 304) / 2 && x < (width + 304) / 2 && y >= 94 && y < 390)
            return {x - (width - 640) / 2, y};
        return {-1000, -1000};
    }
    static uint8_t colour(const Palette& p, int r, int g, int b) {
        int best = 0, score = 0x7fffffff;
        for (int i = 0; i < 256 && i * 3 + 2 < static_cast<int>(p.rgb.size()); ++i) {
            int dr = p.rgb[i * 3] - r, dg = p.rgb[i * 3 + 1] - g, db = p.rgb[i * 3 + 2] - b;
            int d = dr * dr + dg * dg + db * db;
            if (d < score) { score = d; best = i; }
        }
        return static_cast<uint8_t>(best);
    }
    static void background(Canvas8& dst, const WarWindEngine& e) {
        bool main = e.screen == WarWindEngine::Screen::MainMenu && !e.options_handler;
        const auto& texture = main ? e.menu_surface : e.camp_surface;
        for (int y = 0; y < dst.height; y += 32) for (int x = 0; x < dst.width; x += 64)
            dst.blit_surface(texture, main ? 180 : 0, main ? 0 : 48, x, y, 64, 32);
    }
    static void render(Canvas8& dst, WarWindEngine& e) {
        background(dst, e);
        const auto& palette = e.active_palette();
        uint8_t dark = colour(palette, 23, 24, 27), border = colour(palette, 114, 97, 63);
        dst.fill_rect(0, 0, dst.width, 72, dark);
        dst.fill_rect(0, 71, dst.width, 1, border);
        Canvas8 title(160, 16);
        title.draw_text("WAR WIND II", e.font_normal, 0, 0, 160);
        for (int y = 0; y < title.height; ++y) for (int x = 0; x < title.width; ++x)
            if (title.pixels[y * title.width + x]) dst.fill_rect(20 + x * 2, 12 + y * 2, 2, 2, title.pixels[y * title.width + x]);
        std::string heading = main_menu(e) ? enhanced::tr("CHOOSE YOUR CAMPAIGN") : enhanced::tr("CAMPAIGN BRIEFING");
        if (e.options_handler && e.options_handler->panel_open)
            heading = e.options_handler->game_panel ? enhanced::tr("GAME OPTIONS") : enhanced::tr("SOUND OPTIONS");
        enhanced_i18n::draw(dst, heading, e.font_normal, 20, 44, dst.width - 40);
        // TRANSLATORS: the edition's name, shown in the menus' top right corner.
        enhanced_i18n::draw(dst, enhanced::tr("ENHANCED"), e.font_normal, dst.width - 112, 18, 96);
        for (const auto& b : buttons(e, dst.width)) {
            bool hover = b.enabled && b.contains(e.mouse_pos.first, e.mouse_pos.second);
            dst.fill_rect(b.x, b.y, b.w, b.h, hover ? colour(palette, 50, 45, 35) : dark);
            dst.stroke_rect(b.x, b.y, b.x + b.w - 1, b.y + b.h - 1, border);
            int label_y = b.y + (b.h - 12) / 2;
            if (main_menu(e) && b.action >= 1 && b.action <= 4) {
                for (const auto& hit : e.menu_regions) if (hit.action == b.action)
                    dst.blit_surface(e.menu_surface, hit.l, hit.t, b.x + (b.w - (hit.r - hit.l + 1)) / 2,
                        b.y + 12, hit.r - hit.l + 1, hit.b - hit.t + 1);
                label_y = b.y + 140;
            }
            enhanced_i18n::draw_centered(dst, b.label, hover ? e.font_limit : e.font_normal, b.x + 6, label_y, b.w - 12);
            if (!b.enabled)
                enhanced_i18n::draw_centered(dst, enhanced::tr("Unavailable"), e.font_normal, b.x + 6, b.y + 30, b.w - 12);
        }
        if (campaign_shell(e) && e.options_handler && (e.options_handler->panel_open || e.options_handler->confirm)) {
            int x = std::min(164, (dst.width - 336) / 2 - 32) + 32, width = dst.width - x * 2;
            dst.fill_rect(x, 100, width, 296, dark);
            dst.stroke_rect(x, 100, x + width - 1, 395, border);
            dst.blit_surface(e.fb, 168, 94, (dst.width - 640) / 2 + 168, 94, 304, 292);
        } else if (campaign(e)) {
            const Briefing box(dst.width);
            const int x = box.x, width = box.width;
            dst.fill_rect(x, Briefing::top, width, Briefing::height, dark);
            dst.stroke_rect(x, Briefing::top, x + width - 1, Briefing::top + Briefing::height - 1, border);
            auto lines = briefing_lines(e, dst.width);
            const int count = static_cast<int>(lines.size());
            int first = std::clamp(briefing_first(e), 0, Briefing::max_first(count));
            if (e.options_handler) {
                e.options_handler->briefing_first = first;
                e.options_handler->briefing_lines = count;
                e.options_handler->first_lines = count;
            } else { e.camp_briefing_lines = lines; e.camp_scroll = first; }
            for (int row = 0; row < Briefing::rows() && first + row < count; ++row)
                enhanced_i18n::draw(dst, lines[first + row], e.font_normal, x + 14, 116 + row * Briefing::row_height(), box.text_width());
            if (count > Briefing::rows()) {
                const auto [thumb_y, thumb_h] = Briefing::thumb(count, first);
                const bool hover = box.on_track(e.mouse_pos.first, e.mouse_pos.second);
                dst.fill_rect(box.track_x(), Briefing::track_y, Briefing::track_w, Briefing::track_h, colour(palette, 38, 36, 34));
                dst.fill_rect(box.track_x(), thumb_y, Briefing::track_w, thumb_h,
                              hover ? colour(palette, 170, 146, 96) : border);
            }
        }
    }
};
} // namespace ww2
