// Replay input after the specified completed timer. Coordinates are in
// the 640 by 480 client area, including the minimap and command panel.
enum class CampaignButton { drag, left, right, key, hover };
struct CampaignInput {
    unsigned timer;
    CampaignButton button;
    unsigned x, y, x2 = 0, y2 = 0;
};

Passage campaign_input(MainMenu& screen, const CampaignInput& input) {
    const auto send = [&](unsigned msg, unsigned param) {
        return screen.input(msg, param, [](unsigned) {});
    };
    if (input.button == CampaignButton::key) return send(0x100, input.x);
    unsigned pos = input.x | (input.y << 16);
    auto result = screen.pointer(pos);
    if (result.unported || input.button == CampaignButton::hover) return result;
    const bool right = input.button == CampaignButton::right;
    result = send(right ? 0x204 : 0x201, pos);
    if (result.unported) return result;
    if (input.button == CampaignButton::drag) {
        pos = input.x2 | (input.y2 << 16);
        result = screen.pointer(pos);
        if (result.unported) return result;
    }
    return send(right ? 0x205 : 0x202, pos);
}

struct CampaignReplay {
    MainMenu& screen;
    std::span<const CampaignInput> inputs;
    Passage result;
    unsigned start = 0, timer = 0;

    void advance(unsigned step) {
        while (!result.unported && timer < step) {
            while (!result.unported && !inputs.empty() && inputs.front().timer == timer) {
                result = campaign_input(screen, inputs.front());
                inputs = inputs.subspan(1);
            }
            if (!result.unported) result = screen.idle(start + 80 * ++timer);
        }
    }
};
