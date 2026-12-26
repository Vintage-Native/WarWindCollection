#include "sdl3/netplay_ui.hpp"

#include "core/netplay/loopback.hpp"
#include "sdl3/engine.hpp"
#include "sdl3/net_udp.hpp"
#include "sdl3/netplay_cli.hpp"

#include <algorithm>
#include <cstdio>
#include <random>

namespace ww2 {

namespace {

constexpr uint32_t kText = 0x000000;
// Owner tag of the sheet's own buttons in DialogView::pressed.
const char kSheetTag = 0;
constexpr uint32_t kWhite = 0xffffff;

// 0x4486a0: caption, MessageBoxA type and text suffix per level.
struct BoxStyle { const char* caption; const char* suffix; bool yes_no; bool stop_icon; };
constexpr BoxStyle kBoxStyles[4] = {
    {"Informational message", "", false, false},                                  // MB_ICONINFORMATION
    {"Warning message", "\n\nContinue game?", true, false},                       // MB_YESNO | MB_ICONINFORMATION
    {"An ERROR has occurred", "\n\nAbort game?", true, true},                     // MB_YESNO | MB_ICONSTOP
    {"A TERMINAL ERROR has occurred", "\n\nThe game will be terminated.", false, true},  // MB_ICONSTOP
};

void put(std::vector<uint8_t>& rgba, int32_t x, int32_t y, uint32_t rgb) {
    if (x < 0 || y < 0 || x >= 640 || y >= 480) return;
    size_t o = (static_cast<size_t>(y) * 640u + static_cast<size_t>(x)) * 4u;
    rgba[o] = static_cast<uint8_t>(rgb >> 16);
    rgba[o + 1] = static_cast<uint8_t>(rgb >> 8);
    rgba[o + 2] = static_cast<uint8_t>(rgb);
    rgba[o + 3] = 255;
}

bool mouse_xy(const SDL_Event& e, int32_t& x, int32_t& y) {
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION: x = static_cast<int32_t>(e.motion.x); y = static_cast<int32_t>(e.motion.y); return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: x = static_cast<int32_t>(e.button.x); y = static_cast<int32_t>(e.button.y); return true;
    case SDL_EVENT_MOUSE_WHEEL: x = static_cast<int32_t>(e.wheel.mouse_x); y = static_cast<int32_t>(e.wheel.mouse_y); return true;
    default: return false;
    }
}

}  // namespace

// The registry key HKLM\Software\Strategic Simulations Inc.\War Wind 2\1.0,
// kept in the port's preferences file with the other registry values.
class NetplayUi::WizardRegistry : public net::Registry {
public:
    explicit WizardRegistry(WarWindEngine& e) : e_(e) {}
    uint32_t get_dword(const std::string& name, uint32_t def) override {
        auto it = e_.registry.find(name);
        return it != e_.registry.end() ? static_cast<uint32_t>(it->second) : def;
    }
    void set_dword(const std::string& name, uint32_t v) override {
        e_.registry[name] = static_cast<int32_t>(v);
        e_.save_preferences();
    }
    std::string get_string(const std::string& name, size_t size, const std::string& def) override {
        // RegQueryValueExA into a buffer of `size` bytes (0x448c20).
        auto it = e_.registry_strings.find(name);
        std::string v = it != e_.registry_strings.end() ? it->second : def;
        if (size > 0 && v.size() >= size) v.resize(size - 1);
        return v;
    }
    void set_string(const std::string& name, const std::string& v) override {
        e_.registry_strings[name] = v;
        e_.save_preferences();
    }

private:
    WarWindEngine& e_;
};

NetplayUi::NetplayUi(WarWindEngine& engine, SDL_Window* window)
    : engine_(engine), window_(window), view_(engine.font_normal), registry_(std::make_unique<WizardRegistry>(engine)) {
    view_.owner_draw = [this](std::vector<uint8_t>& rgba, uint16_t id, const DialogRect& r) {
        // WM_DRAWITEM (0x441bf0): BitBlt of the wizard bitmap, 120 x 225
        // pixels at the control's origin, clipped to the page.
        if (id != 0x65 || !wiz_bitmap_ || stage_ != Stage::Wizard) return;
        const auto& b = *wiz_bitmap_;
        SheetLayout l = sheet_layout();
        DialogRect page{l.page_x, l.page_y, DialogView::dlu_x(276), DialogView::dlu_y(140)};
        for (int32_t y = 0; y < std::min(b.height, 225); ++y) {
            for (int32_t x = 0; x < std::min(b.width, 120); ++x) {
                int32_t px = r.x + x, py = r.y + y;
                if (!page.contains(px, py)) continue;
                uint8_t i = b.pixels[static_cast<size_t>(y) * static_cast<size_t>(b.width) + static_cast<size_t>(x)];
                put(rgba, px, py, wiz_rgb_[i]);
            }
        }
    };
}

NetplayUi::~NetplayUi() = default;

std::string NetplayUi::res(uint32_t index) const { return engine_.res0_string(static_cast<int32_t>(index)); }

// ---- Entry and exit ----

void NetplayUi::enter_from_main_menu() {
    // 0x424649: click, stop the music, then 0x43c000 -> 0x44c950(0x43bae0).
    engine_.audio.handle(SoundCue{SoundPlayCue{static_cast<int32_t>(0x800203e2u), false}});
    engine_.audio.stop_music();
    engine_.hover_region = std::nullopt;
    black_ = false;
    cursor_hidden_ = false;
    boxes_.clear();

    // 0x43be66 -> 0x4435e0.
    auto templates = std::array<ui::DialogTemplate, 6>{};
    for (uint16_t i = 0; i < 6; ++i) {
        auto t = ui::load_dialog_template(engine_.exe_data, static_cast<uint16_t>(net::NetWizard::kFirstPage + i));
        if (!t) {
            message_box(3, "dialog " + std::to_string(net::NetWizard::kFirstPage + i) + " not found in WARWIND2.EXE");
            return;
        }
        templates[i] = *t;
    }
    // 0x443ad0: registry "NetSetup Wizard Name", default "WIZ1".
    wiz_bitmap_ = ui::load_bitmap_resource(engine_.exe_data, registry_->get_string("NetSetup Wizard Name", 0x20, "WIZ1"));
    if (wiz_bitmap_) {
        // CreatePalette from the 236 entries at 0x8cd4a8 (game palette
        // entries 10..245 of 0x8cd480), SelectPalette + RealizePalette on
        // the main window's DC, then CreateDIBitmap(CBM_INIT, DIB_RGB_COLORS):
        // on the 8-bit display each colour-table entry becomes the nearest
        // logical-palette colour (GDI nearest match: least squared RGB
        // distance, lowest index on ties; inferred from Windows behaviour).
        const Palette& pal = engine_.menu_palette;
        const auto& src = wiz_bitmap_->palette_rgb;
        for (size_t i = 0; i < 256; ++i) {
            if (i * 3 + 2 >= src.size()) { wiz_rgb_[i] = 0; continue; }
            const int32_t r = src[i * 3], g = src[i * 3 + 1], b = src[i * 3 + 2];
            int32_t best = -1;
            size_t best_k = 10;
            for (size_t k = 10; k < 246; ++k) {
                const int32_t dr = r - pal.rgb[k * 3], dg = g - pal.rgb[k * 3 + 1], db = b - pal.rgb[k * 3 + 2];
                const int32_t dist = dr * dr + dg * dg + db * db;
                if (best < 0 || dist < best) { best = dist; best_k = k; }
            }
            wiz_rgb_[i] = (uint32_t{pal.rgb[best_k * 3]} << 16) | (uint32_t{pal.rgb[best_k * 3 + 1]} << 8) | pal.rgb[best_k * 3 + 2];
        }
    }

    udp_ = std::make_unique<UdpTransport>();
    net::WizardServices s;
    s.str = [this](uint32_t id) { return res(id & 0xffffu); };
    s.message_box = [this](int32_t level, const std::string& text) { message_box(level, text); };
    s.dp = udp_.get();
    s.registry = registry_.get();
    wizard_ = std::make_unique<net::NetWizard>(std::move(s));
    wizard_->build(templates);
    stage_ = Stage::Wizard;
    wizard_->sheet().start();
}

void NetplayUi::enter_lobby(std::unique_ptr<net::Transport> transport) {
    engine_.hover_region = std::nullopt;
    transport_ = std::move(transport);
    black_ = false;         // the wizard is skipped; the lobby opens over the menu art
    cursor_hidden_ = false;
    boxes_.clear();
    stage_ = Stage::Joining;
}

void NetplayUi::wizard_closed() {
    // After PropertySheetA (0x4435e0).
    net::NetWizard& w = *wizard_;
    if (!w.session_ready()) {
        // count = 0: the tick goes to the main-menu handler.
        back_to_main_menu();
        return;
    }
    if (w.single_player()) {
        udp_.reset();
        transport_ = std::make_unique<net::SoloTransport>(w.player_name());
    }
    black_ = false;
    open_lobby();
}

void NetplayUi::open_lobby() {
    net::Transport& t = udp_ ? static_cast<net::Transport&>(*udp_) : *transport_;
    std::random_device rd;
    session_ = std::make_unique<net::NetSession>(t, rd());
    session_->set_options(net::encode_options(engine_.game_options.values));

    net::LobbyServices s;
    s.str = [this](uint32_t id) { return res(id & 0xffffu); };
    s.message_box = [this](int32_t level, const std::string& text) { message_box(level, text); };
    s.music = [this](int32_t track) { engine_.audio.play_music(track); };
    s.clock = [] { return static_cast<uint32_t>(SDL_GetTicks()); };
    s.network_dir = find_network_dir(engine_.app_dir);
    s.executable = &engine_.executable;
    auto tmpl = ui::load_dialog_template(engine_.exe_data, net::LobbyDialog::kDialogId);
    if (!tmpl) {
        message_box(3, "dialog 607 not found in WARWIND2.EXE");
        return;
    }
    lobby_proc_ = std::make_unique<net::LobbyDialog>(*session_, std::move(s));
    lobby_ = std::make_unique<ui::Dialog>(*tmpl, *lobby_proc_);
    stage_ = Stage::Lobby;
    lobby_->create();
}

void NetplayUi::lobby_ended(int32_t result) {
    // 0x464ab0: 0x464af0(ret == 8); 2 -> 0x4434b0 and return 0.
    lobby_proc_->after_dialog(result);
    if (result != 8) {
        back_to_main_menu();
        return;
    }
    // [0x8d1da8] = 1; back in 0x43be66: SetCursor(NULL), black fill, 0x43ad50.
    session_->lobby_closed(lobby_proc_->block(), lobby_proc_->slots(), lobby_proc_->local_side());
    session_->set_lobby_listener(nullptr);
    cursor_hidden_ = true;
    black_ = true;
    lobby_.reset();
    lobby_proc_.reset();
    std::unique_ptr<net::Transport> t = udp_ ? std::unique_ptr<net::Transport>(std::move(udp_)) : std::move(transport_);
    engine_.start_netplay(std::move(t), std::move(session_));
    stage_ = Stage::Handshake;
}

void NetplayUi::shutdown_network() {
    // 0x4434b0.
    lobby_.reset();
    lobby_proc_.reset();
    session_.reset();
    if (udp_) udp_->shutdown();
    udp_.reset();
    transport_.reset();
    engine_.stop_netplay();
}

void NetplayUi::back_to_main_menu() {
    // 0x424f00 enter: stop music, music 8, network shutdown.
    shutdown_network();
    wizard_.reset();
    stage_ = Stage::Idle;
    black_ = false;
    cursor_hidden_ = false;
    if (window_) SDL_StopTextInput(window_);
    engine_.screen = WarWindEngine::Screen::MainMenu;
    engine_.audio.stop_music();
    engine_.audio.play_music(MovementWorld::kMenuMusicTrack);
}

// ---- Message loop ----

void NetplayUi::idle() {
    const uint32_t now = static_cast<uint32_t>(SDL_GetTicks());
    switch (stage_) {
    case Stage::Idle:
        return;
    case Stage::Wizard:
        wizard_->idle(now);
        wizard_->sheet().apply_posted();
        if (wizard_->sheet().closed()) wizard_closed();
        return;
    case Stage::Joining: {
        // --net-join: CreatePlayer finishes before the lobby opens.
        auto* udp = dynamic_cast<UdpTransport*>(transport_.get());
        if (udp && !udp->joined()) {
            while (auto ev = udp->poll()) {
                if (ev->kind == net::TransportEvent::Kind::SessionLost) { back_to_main_menu(); return; }
            }
            return;
        }
        open_lobby();
        return;
    }
    case Stage::Lobby:
        lobby_->run_timers(now);
        if (lobby_->ended()) lobby_ended(*lobby_->result());
        return;
    case Stage::Handshake: {
        // 0x43bbfa: the engine drives the handshake (netplay_idle) and loads
        // the map; the screen ends when the match starts or the roster empties.
        if (engine_.screen == WarWindEngine::Screen::Mission) {
            stage_ = Stage::Idle;
            black_ = false;
            cursor_hidden_ = false;
            return;
        }
        net::NetSession* s = engine_.netplay_session();
        if (!s || s->phase() == net::NetSession::Phase::Ended) back_to_main_menu();
        return;
    }
    }
}

// ---- Message boxes (0x4486a0) ----

void NetplayUi::message_box(int32_t level, const std::string& text) {
    // 0x4486a0: a level outside 0..3 becomes 3 (terminal). The text, with
    // its suffix, is also written to a CRT stream with fprintf (0x4a8760 on
    // 0x4d11f0, taken to be stderr) followed by "\n".
    if (level < 0 || level > 3) level = 3;
    std::string full = text + kBoxStyles[level].suffix;
    std::fprintf(stderr, "%s\n", full.c_str());
    boxes_.push_back(Box{level, std::move(full), std::nullopt});
}

NetplayUi::BoxLayout NetplayUi::box_layout(const Box& m) const {
    // MessageBoxA layout: icon at the left, wrapped text, centred buttons
    // (sizes inferred from Windows 95 defaults: 32 x 32 icon, 50 x 14 dlu buttons).
    BoxLayout l;
    const BoxStyle& st = kBoxStyles[m.level];
    const int32_t lh = view_.line_height() + 1;
    const int32_t max_text = 400;
    // Word wrap like DrawText(DT_WORDBREAK).
    std::string line;
    auto flush = [&] { l.lines.push_back(line); line.clear(); };
    for (size_t i = 0; i <= m.text.size(); ++i) {
        if (i == m.text.size() || m.text[i] == '\n') { flush(); continue; }
        if (m.text[i] == '\r') continue;
        size_t j = i;
        while (j < m.text.size() && m.text[j] != ' ' && m.text[j] != '\n' && m.text[j] != '\r') ++j;
        std::string word = m.text.substr(i, j - i);
        std::string cand = line.empty() ? word : line + " " + word;
        if (!line.empty() && view_.text_width(cand) > max_text) { flush(); line = word; }
        else line = cand;
        i = j - 1;
        if (j < m.text.size() && m.text[j] == ' ') i = j;
    }
    int32_t text_w = 0;
    for (const auto& s : l.lines) text_w = std::max(text_w, view_.text_width(s));
    const int32_t text_h = static_cast<int32_t>(l.lines.size()) * lh;
    l.labels = st.yes_no ? std::vector<std::string>{"Yes", "No"} : std::vector<std::string>{"OK"};
    const int32_t bw = DialogView::dlu_x(50), bh = DialogView::dlu_y(14), gap = 6;
    const int32_t buttons_w = static_cast<int32_t>(l.labels.size()) * bw + (static_cast<int32_t>(l.labels.size()) - 1) * gap;
    const int32_t body_w = std::max(32 + 12 + text_w, buttons_w);
    const int32_t client_w = body_w + 2 * 12;
    const int32_t body_h = std::max(32, text_h);
    const int32_t client_h = 12 + body_h + 12 + bh + 12;
    const int32_t ow = std::max(client_w + 2 * DialogView::kFrame, view_.text_width(st.caption) + 60);
    const int32_t oh = client_h + 2 * DialogView::kFrame + DialogView::kCaption;
    l.outer = DialogRect{(640 - ow) / 2, (480 - oh) / 2, ow, oh};
    l.client = DialogRect{l.outer.x + DialogView::kFrame, l.outer.y + DialogView::kFrame + DialogView::kCaption,
                          ow - 2 * DialogView::kFrame, client_h};
    l.icon = DialogRect{l.client.x + 12, l.client.y + 12, 32, 32};
    l.text_x = l.icon.x + 32 + 12;
    l.text_y = l.client.y + 12 + (body_h - text_h) / 2;
    int32_t bx = l.client.x + (l.client.w - buttons_w) / 2;
    const int32_t by = l.client.y + 12 + body_h + 12;
    for (size_t i = 0; i < l.labels.size(); ++i) {
        l.buttons.push_back(DialogRect{bx, by, bw, bh});
        bx += bw + gap;
    }
    return l;
}

void NetplayUi::box_answer(int32_t button) {
    // IDOK 1, IDYES 6, IDNO 7; termination per level (0x4487b3).
    const Box m = boxes_.front();
    boxes_.pop_front();
    const bool yes_no = kBoxStyles[m.level].yes_no;
    const int32_t id = yes_no ? (button == 0 ? 6 : 7) : 1;
    bool terminate = false;
    if (m.level == 1) terminate = id == 7;
    else if (m.level == 2) terminate = id == 6;
    else if (m.level == 3) terminate = true;
    if (terminate) {
        // 0x4434b0, then exit().
        shutdown_network();
        boxes_.clear();
        stage_ = Stage::Idle;
        engine_.options_quit_requested = true;
    }
}

bool NetplayUi::handle_box_event(const SDL_Event& e) {
    Box& m = boxes_.front();
    BoxLayout l = box_layout(m);
    int32_t mx = 0, my = 0;
    if (e.type == SDL_EVENT_KEY_DOWN) {
        const SDL_Keycode k = e.key.key;
        if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) { box_answer(0); return true; }
        if (k == SDLK_ESCAPE) {
            // Esc closes only boxes with a Cancel or a lone OK.
            if (!kBoxStyles[m.level].yes_no) box_answer(0);
            return true;
        }
        if (kBoxStyles[m.level].yes_no && k == SDLK_Y) { box_answer(0); return true; }
        if (kBoxStyles[m.level].yes_no && k == SDLK_N) { box_answer(1); return true; }
        return true;
    }
    if (!mouse_xy(e, mx, my)) return e.type != SDL_EVENT_QUIT;
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
        for (size_t i = 0; i < l.buttons.size(); ++i) {
            if (l.buttons[i].contains(mx, my)) m.pressed = static_cast<int32_t>(i);
        }
    } else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && m.pressed) {
        int32_t b = *m.pressed;
        m.pressed.reset();
        if (l.buttons[static_cast<size_t>(b)].contains(mx, my)) box_answer(b);
    }
    return true;
}

void NetplayUi::draw_box(std::vector<uint8_t>& rgba, const Box& m) const {
    BoxLayout l = box_layout(m);
    const BoxStyle& st = kBoxStyles[m.level];
    view_.draw_window(rgba, l.outer, st.caption);
    // Icon: IDI_ASTERISK (white disc, blue "i") or IDI_HAND (red disc, white X).
    for (int32_t y = 0; y < 32; ++y) {
        for (int32_t x = 0; x < 32; ++x) {
            int32_t dx = 2 * x - 31, dy = 2 * y - 31, rr = dx * dx + dy * dy;
            if (rr > 29 * 29) continue;
            uint32_t col = st.stop_icon ? 0xff0000 : kWhite;
            if (rr > 27 * 27) col = st.stop_icon ? 0x800000 : kText;
            put(rgba, l.icon.x + x, l.icon.y + y, col);
        }
    }
    if (st.stop_icon) {
        for (int32_t k = -6; k <= 6; ++k) {
            for (int32_t t = -1; t <= 1; ++t) {
                put(rgba, l.icon.x + 16 + k + t, l.icon.y + 16 + k, kWhite);
                put(rgba, l.icon.x + 16 + k + t, l.icon.y + 16 - k, kWhite);
            }
        }
    } else {
        view_.fill(rgba, DialogRect{l.icon.x + 14, l.icon.y + 6, 4, 4}, 0x0000ff);
        view_.fill(rgba, DialogRect{l.icon.x + 14, l.icon.y + 13, 4, 13}, 0x0000ff);
    }
    const int32_t lh = view_.line_height() + 1;
    for (size_t i = 0; i < l.lines.size(); ++i) {
        view_.text(rgba, l.lines[i], l.text_x, l.text_y + static_cast<int32_t>(i) * lh, kText, l.client);
    }
    for (size_t i = 0; i < l.buttons.size(); ++i) {
        view_.push_button(rgba, l.buttons[i], l.labels[i], true, i == 0, m.pressed && *m.pressed == static_cast<int32_t>(i));
    }
}

// ---- Wizard sheet ----

NetplayUi::SheetLayout NetplayUi::sheet_layout() const {
    // comctl32 wizard frame, sizes in dialog units (inferred layout): the
    // 276 x 140 page at (7, 7), an etched line 4 below it, and the buttons
    // < Back / Next > (or Finish) / Cancel, 50 x 14 each, at the bottom right.
    SheetLayout l;
    const int32_t cw = DialogView::dlu_x(290), ch = DialogView::dlu_y(181);
    const int32_t ow = cw + 2 * DialogView::kFrame, oh = ch + 2 * DialogView::kFrame + DialogView::kCaption;
    l.outer = DialogRect{(640 - ow) / 2, (480 - oh) / 2, ow, oh};
    l.client = DialogRect{l.outer.x + DialogView::kFrame, l.outer.y + DialogView::kFrame + DialogView::kCaption, cw, ch};
    l.page_x = l.client.x + DialogView::dlu_x(7);
    l.page_y = l.client.y + DialogView::dlu_y(7);
    l.line_y = l.client.y + DialogView::dlu_y(151);
    const int32_t by = l.client.y + DialogView::dlu_y(160), bw = DialogView::dlu_x(50), bh = DialogView::dlu_y(14);
    l.back = DialogRect{l.client.x + DialogView::dlu_x(126), by, bw, bh};
    l.next = DialogRect{l.client.x + DialogView::dlu_x(176), by, bw, bh};
    l.cancel = DialogRect{l.client.x + DialogView::dlu_x(233), by, bw, bh};
    return l;
}

bool NetplayUi::handle_wizard_event(const SDL_Event& e) {
    net::PropertySheet& sheet = wizard_->sheet();
    ui::Dialog* page = sheet.current_dialog();
    SheetLayout l = sheet_layout();
    const uint32_t flags = sheet.wiz_buttons();
    const bool finish = (flags & net::kPswizbFinish) != 0;
    const void* tag = &kSheetTag;

    if (e.type == SDL_EVENT_KEY_DOWN) {
        if (e.key.key == SDLK_ESCAPE) { sheet.press(net::SheetButton::Cancel); return true; }
        if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) {
            sheet.press(finish ? net::SheetButton::Finish : net::SheetButton::Next);
            return true;
        }
    }
    int32_t mx = 0, my = 0;
    if (mouse_xy(e, mx, my)) {
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
            if (l.back.contains(mx, my) && (flags & net::kPswizbBack)) { view_.pressed = std::make_pair(tag, uint16_t{0}); return true; }
            if (l.next.contains(mx, my) && (finish || (flags & net::kPswizbNext))) { view_.pressed = std::make_pair(tag, uint16_t{1}); return true; }
            if (l.cancel.contains(mx, my)) { view_.pressed = std::make_pair(tag, uint16_t{2}); return true; }
        }
        if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && view_.pressed && view_.pressed->first == tag) {
            uint16_t b = view_.pressed->second;
            view_.pressed.reset();
            const DialogRect& r = b == 0 ? l.back : b == 1 ? l.next : l.cancel;
            if (r.contains(mx, my)) {
                if (b == 0) sheet.press(net::SheetButton::Back);
                else if (b == 1) sheet.press(finish ? net::SheetButton::Finish : net::SheetButton::Next);
                else sheet.press(net::SheetButton::Cancel);
            }
            return true;
        }
    }
    const DialogRect pr{l.page_x, l.page_y, DialogView::dlu_x(276), DialogView::dlu_y(140)};
    const bool outside_down = (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_WHEEL) && !pr.contains(mx, my);
    if (page && !outside_down) {
        view_.handle_event(*page, e, l.page_x, l.page_y, window_);
        sheet.apply_posted();
    }
    return e.type != SDL_EVENT_QUIT;
}

void NetplayUi::draw_wizard(std::vector<uint8_t>& rgba) {
    net::PropertySheet& sheet = wizard_->sheet();
    SheetLayout l = sheet_layout();
    const std::string caption = sheet.current() >= 0 ? sheet.page(static_cast<size_t>(sheet.current())).title : std::string{};
    view_.draw_window(rgba, l.outer, caption);
    if (ui::Dialog* page = sheet.current_dialog()) {
        // The page is a child window: its controls are clipped to the
        // 276 x 140 dlu page (501's list box reaches past the bottom).
        std::vector<uint8_t> layer = rgba;
        view_.draw_controls(layer, *page, l.page_x, l.page_y);
        const DialogRect pr{l.page_x, l.page_y, DialogView::dlu_x(276), DialogView::dlu_y(140)};
        for (int32_t y = std::max(0, pr.y); y < std::min(480, pr.y + pr.h); ++y) {
            const size_t row = static_cast<size_t>(y) * 640u * 4u;
            const size_t x0 = static_cast<size_t>(std::max(0, pr.x)) * 4u;
            const size_t x1 = static_cast<size_t>(std::min(640, pr.x + pr.w)) * 4u;
            std::copy(layer.begin() + static_cast<ptrdiff_t>(row + x0), layer.begin() + static_cast<ptrdiff_t>(row + x1),
                      rgba.begin() + static_cast<ptrdiff_t>(row + x0));
        }
    }
    view_.etched_hline(rgba, l.client.x + DialogView::dlu_x(7), l.line_y, DialogView::dlu_x(276));
    const uint32_t flags = sheet.wiz_buttons();
    const bool finish = (flags & net::kPswizbFinish) != 0;
    auto down = [&](uint16_t b) {
        return view_.pressed && view_.pressed->first == static_cast<const void*>(&kSheetTag) && view_.pressed->second == b &&
               (b == 0 ? l.back : b == 1 ? l.next : l.cancel).contains(mouse_x_, mouse_y_);
    };
    view_.push_button(rgba, l.back, "< Back", (flags & net::kPswizbBack) != 0, false, down(0));
    view_.push_button(rgba, l.next, finish ? "Finish" : "Next >", finish || (flags & net::kPswizbNext) != 0, true, down(1));
    view_.push_button(rgba, l.cancel, "Cancel", true, false, down(2));
    view_.draw_popups(rgba);
}

// ---- Lobby window ----

DialogRect NetplayUi::lobby_outer() const {
    // DialogBoxParamA(607) at (0, 0).
    const auto& t = lobby_->tmpl();
    const int32_t w = DialogView::dlu_x(t.cx) + 2 * DialogView::kFrame;
    const int32_t h = DialogView::dlu_y(t.cy) + 2 * DialogView::kFrame + DialogView::kCaption;
    return DialogRect{DialogView::dlu_x(t.x), DialogView::dlu_y(t.y), w, h};
}

// ---- Events and drawing ----

bool NetplayUi::handle_event(const SDL_Event& e) {
    if (stage_ == Stage::Idle && boxes_.empty()) return false;
    if (e.type == SDL_EVENT_QUIT) return false;
    int32_t mx = 0, my = 0;
    if (mouse_xy(e, mx, my)) { mouse_x_ = mx; mouse_y_ = my; }
    if (!boxes_.empty()) return handle_box_event(e);
    switch (stage_) {
    case Stage::Wizard:
        return handle_wizard_event(e);
    case Stage::Lobby: {
        DialogRect o = lobby_outer();
        view_.handle_event(*lobby_, e, o.x + DialogView::kFrame, o.y + DialogView::kFrame + DialogView::kCaption, window_);
        return true;
    }
    default:
        return true;   // the screen ignores input otherwise
    }
}

void NetplayUi::render(std::vector<uint8_t>& rgba) {
    if (stage_ == Stage::Idle && boxes_.empty()) return;
    if (black_) {
        std::fill(rgba.begin(), rgba.end(), uint8_t{0});
        for (size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
    } else {
        // The background drawn on enter (RES.004[6], the main-menu art).
        engine_.fb.reset_clip();
        engine_.fb.blit_surface(engine_.menu_surface, 0, 0, 0, 0, 640, 480);
        engine_.fb.convert_to_rgba(engine_.menu_palette, rgba);
    }
    if (stage_ == Stage::Wizard) draw_wizard(rgba);
    if (stage_ == Stage::Lobby && lobby_) {
        DialogRect o = lobby_outer();
        DialogRect c = view_.draw_window(rgba, o, lobby_->caption);
        view_.draw_controls(rgba, *lobby_, c.x, c.y);
        view_.draw_popups(rgba);
    }
    if (!boxes_.empty()) draw_box(rgba, boxes_.front());
    draw_cursor(rgba);
}

void NetplayUi::draw_cursor(std::vector<uint8_t>& rgba) const {
    if (cursor_hidden_) return;
    // Over a window: IDC_ARROW. Over the screen behind: IDC_NO (0x43bae0's
    // WM_SETCURSOR). Shapes after the Windows 95 cursors.
    bool over_window = !boxes_.empty() && box_layout(boxes_.front()).outer.contains(mouse_x_, mouse_y_);
    if (stage_ == Stage::Wizard) over_window = over_window || sheet_layout().outer.contains(mouse_x_, mouse_y_);
    if (stage_ == Stage::Lobby && lobby_) over_window = over_window || lobby_outer().contains(mouse_x_, mouse_y_);
    const int32_t x0 = mouse_x_, y0 = mouse_y_;
    if (over_window) {
        static constexpr const char* kArrow[] = {
            "X", "XX", "X.X", "X..X", "X...X", "X....X", "X.....X", "X......X", "X.......X", "X........X",
            "X.....XXXXX", "X..X..X", "X.X X..X", "XX  X..X", "X    X..X", "     X..X", "      X..X", "      X..X", "       XX"};
        for (int32_t y = 0; y < 19; ++y) {
            const char* row = kArrow[y];
            for (int32_t x = 0; row[x]; ++x) {
                if (row[x] == 'X') put(rgba, x0 + x, y0 + y, kText);
                else if (row[x] == '.') put(rgba, x0 + x, y0 + y, kWhite);
            }
        }
        return;
    }
    // IDC_NO: a ring with a slash, hot spot in the middle.
    for (int32_t y = -10; y <= 10; ++y) {
        for (int32_t x = -10; x <= 10; ++x) {
            int32_t rr = x * x + y * y;
            bool ring = rr <= 100 && rr >= 49;
            bool slash = std::abs(x + y) <= 1 && rr < 49;
            bool edge = (rr <= 121 && rr > 100) || (rr < 49 && rr >= 36 && !slash);
            if (ring || slash) put(rgba, x0 + x, y0 + y, kText);
            else if (edge) put(rgba, x0 + x, y0 + y, kWhite);
        }
    }
}

}  // namespace ww2
