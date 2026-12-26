// checks/ww1/check-campaign-spells.py. Six player replays and three prepared controls.
struct CampaignSpell {
    unsigned level, actor, slot, target, x, y, key, pan_x, pan_y, tx, ty, fixture;
    struct Frame { unsigned step, state, rng, events, pass, cells, sprites, pixels; };
    std::span<const Frame> frames;
};
#include "campaign_spell_refs.inc"

unsigned sprite_queue_crc(const Memory& m) {
    std::vector<std::uint8_t> bytes;
    for (unsigned priority = 0; priority < m.u32(0x5425a0, 0); ++priority) {
        const unsigned bucket = m.u32(0x5425ac, 0) + priority * 8;
        for (auto node = m.u32(bucket, 0); node; node = m.u32(node, 0)) {
            if (m.u16(node + 4, 0) != 1) continue;
            bytes.push_back(priority);
            bytes.push_back(priority >> 8);
            for (unsigned i = 4; i < 28; ++i) bytes.push_back(m.u8(node + i, 0));
        }
    }
    return crc32(bytes);
}

void prepare_spell_target(MainMenu& screen, unsigned fixture) {
    auto& m = screen.memory;
    if (fixture == 1) {
        constexpr unsigned house = 0x5044a0 + 124 * 352;
        const auto sub = m.u8(house, 0);
        const auto pos = m.u32(house + 4, 0);
        const auto frame = m.u16(house + 79, 0);
        constexpr unsigned copies[][2] = {{24, 95}, {26, 99}, {27, 103}};
        for (auto [type, x] : copies) {
            m.w8(house, type, 0);
            m.w32(house + 4, x | 176 << 16, 0);
            m.w16(house + 79, 1, 0);
            screen.remember_image(352);
        }
        m.w8(house, sub, 0);
        m.w32(house + 4, pos, 0);
        m.w16(house + 79, frame, 0);
    } else if (fixture == 2) {
        m.w16(0x503f28 + 7 + 2, 0, 0);
    } else if (fixture == 3) {
        screen.place_vehicle_command(2, 186 * 192 + 185);
    }
}

void campaign_spell_test(Suite& suite, MainMenu& screen, const CampaignSpell& test) {
    auto& m = screen.memory;
    const auto label = "Level " + std::to_string(test.level) + " spell on " + std::to_string(test.target) +
                       (test.fixture ? " fixture " + std::to_string(test.fixture) : "");
    m.w32(0x4b2744, 0, 0);
    auto result = screen.pointer(320 | 240 << 16);
    screen.apply_game_settings();
    prepare_spell_target(screen, test.fixture);
    const unsigned t = 0x5044a0 + 124 * test.actor, u = 0x4ea7a0 + 120 * test.slot;
    std::vector<std::uint8_t> bytes;
    const auto add = [&](unsigned at, unsigned n) {
        for (unsigned i = 0; i < n; ++i) bytes.push_back(m.u8(at + i, 0));
    };
    const auto hash = [&](unsigned at, unsigned n) {
        bytes.clear();
        add(at, n);
        return crc32(bytes);
    };
    unsigned timer = 0;
    for (const auto& f : test.frames) {
        while (!result.unported && timer < f.step) {
            if (timer == 2) result = campaign_input(screen, {timer, CampaignButton::left, test.x, test.y});
            if (timer == 3) result = campaign_input(screen, {timer, CampaignButton::key, 'C', 0});
            if (timer == 4) result = campaign_input(screen, {timer, CampaignButton::key, test.key, 0});
            if (timer == 5 && test.pan_x)
                result = campaign_input(screen, {timer, CampaignButton::right, test.pan_x, test.pan_y});
            if (timer == 6) result = campaign_input(screen, {timer, CampaignButton::left, test.tx, test.ty});
            if (!result.unported) result = screen.idle(++timer * 80);
        }
        if (result.unported) {
            suite.out << label << " timer " << timer << " stop " << std::hex << result.unported << std::dec << '\n';
            suite.report(label + " dispatch", false);
            return;
        }
        bytes.clear();
        add(0x4b60ec, 36); add(0x4b6168, 12); add(0x4b2640, 2); add(0x4b274c, 2);
        add(0x4b264c, 1); add(0x4b271c, 12); add(0x4da378, 368); add(0x5440e2, 4);
        add(t, 41); add(u, 4); add(u + 12, 108); add(0x5044a0 + 124 * test.target, 41);
        add(0x4b3ae4, 4); add(0x4b274e, 6);
        if (test.level == 14) {
            constexpr unsigned enemies[][2] = {{52, 61}, {54, 63}};
            for (auto [enemy, slot] : enemies) {
                add(0x5044a0 + 124 * enemy, 41);
                add(0x4ea7a0 + 120 * slot, 4);
                add(0x4ea7ac + 120 * slot, 108);
            }
        }
        add(0x503f28, 1400);
        const auto name = label + " timer " + std::to_string(f.step);
        const auto state = crc32(bytes);
        suite.report(name + " caster, target and command", state == f.state);
        suite.report(name + " clock and RNG", m.u32(0x542530, 0) == f.step && screen.rng.state() == f.rng);
        suite.report(name + " events and maps", hash(0x5425b8, 0x1a5e) == f.events &&
                     hash(kPassMaps, kPassMapsSize) == f.pass && hash(0x4f1f28, 0x12000) == f.cells);
        suite.report(name + " sprite order", sprite_queue_crc(m) == f.sprites);
        suite.report(name + " pixels", crc32(screen.front().pixels) == f.pixels);
    }
}
