#include "core/netplay/wizard.hpp"

#include <cstdio>
#include <cstdlib>
#include <utility>

namespace ww2::net {

namespace {

// Control ids of the wizard pages (dialogs 500..505).
constexpr uint16_t kProviderList = 0x1f8;    // 501
constexpr uint16_t kPasswordEdit = 0x1fb;    // 502
constexpr uint16_t kCreateRadio = 0x3ec;     // 502 ([0x4dc03c])
constexpr uint16_t kConnectRadio = 0x3ed;    // 502 ([0x4dc01c])
constexpr uint16_t kHostJoinHint = 0x3ef;    // 502
constexpr uint16_t kGameNameEdit = 0x1fc;    // 503
constexpr uint16_t kSessionList = 0x1f7;     // 504
constexpr uint16_t kPlayerNameEdit = 0x1fa;  // 505

// RES.000 strings.
constexpr uint32_t kStrWizardTitle = 0x2cc;
constexpr uint32_t kStrSinglePlayer = 0x2da;
constexpr uint32_t kStrEnterName = 0x2dc;
constexpr uint32_t kStrCreateHint = 0x2de;
constexpr uint32_t kStrConnectHint = 0x2df;
constexpr uint32_t kStrPasswordOrFull = 0x2e0;
constexpr uint32_t kStrNoDirectPlay1 = 0x2e1;
constexpr uint32_t kStrBadGuid = 0x2e2;
constexpr uint32_t kStrLbErr = 0x2e3;
constexpr uint32_t kStrCreateSession = 0x2e4;
constexpr uint32_t kStrOpenSession = 0x2e5;
constexpr uint32_t kStrCreatePlayer = 0x2e6;
constexpr uint32_t kStrNoDirectPlay2 = 0x2ff;

// Registry values (HKLM\Software\Strategic Simulations Inc.\War Wind 2\1.0).
constexpr const char* kRegProvider = "NetSetup Provider";
constexpr const char* kRegQuickCreate = "NetSetup QCreate";
constexpr const char* kRegPassword = "NetSetup Password";
constexpr const char* kRegGameName = "NetSetup Game Name";
constexpr const char* kRegPlayerName = "NetSetup Player Name";

// DirectPlay errors CreatePlayer retries on (0x44300a): DPERR_CANTADDPLAYER
// and DPERR_CANTCREATEPLAYER.
constexpr int32_t kDpErrCantAddPlayer = static_cast<int32_t>(0x88770028u);
constexpr int32_t kDpErrCantCreatePlayer = static_cast<int32_t>(0x8877003cu);

// "...error=[%x,%d]" with (hr, hr & 0xffff).
std::string format_hr(const std::string& fmt, int32_t hr) {
    char buf[512];
    std::snprintf(buf, sizeof(buf), fmt.c_str(), static_cast<uint32_t>(hr), static_cast<int32_t>(static_cast<uint32_t>(hr) & 0xffffu));
    return buf;
}

}  // namespace

// ---- PropertySheet ----

void PropertySheet::add_page(ui::DialogTemplate tmpl, PageProc& proc, std::string title) {
    proc.sheet = this;
    Page p;
    p.tmpl = std::move(tmpl);
    p.proc = &proc;
    p.title = std::move(title);
    pages_.push_back(std::move(p));
}

void PropertySheet::set_result(ui::Dialog& d, int32_t v) {
    for (auto& p : pages_) {
        if (p.dialog.get() == &d) {
            p.msg_result = v;
            return;
        }
    }
}

int32_t PropertySheet::send_notify(size_t index, int32_t code) {
    Page& p = pages_[index];
    p.msg_result = 0;   // DefDlgProc
    const bool handled = p.proc->notify(*p.dialog, code);
    return handled ? p.msg_result : 0;
}

bool PropertySheet::activate(int32_t index, int32_t direction) {
    // comctl32 SetCurSel: create the page on first use, send PSN_SETACTIVE,
    // and when it answers -1 try the next page in the direction of travel.
    while (index >= 0 && index < static_cast<int32_t>(pages_.size())) {
        Page& p = pages_[static_cast<size_t>(index)];
        if (!p.dialog) {
            p.dialog = std::make_unique<ui::Dialog>(p.tmpl, *p.proc);
            p.dialog->caption = p.title;
            p.dialog->create();
        }
        const int32_t r = send_notify(static_cast<size_t>(index), kPsnSetActive);
        if (r == -1) {
            index += direction;
            continue;
        }
        current_ = index;
        return true;
    }
    return false;
}

void PropertySheet::start() {
    closed_ = false;
    cancelled_ = false;
    current_ = -1;
    activate(0, 1);
    apply_posted();
}

void PropertySheet::press(SheetButton b) {
    if (closed_ || current_ < 0) return;
    const size_t cur = static_cast<size_t>(current_);
    switch (b) {
        case SheetButton::Back: {
            if (!(buttons_ & kPswizbBack)) break;
            const int32_t r = send_notify(cur, kPsnWizBack);
            if (r == -1) break;
            activate(current_ - 1, -1);
            break;
        }
        case SheetButton::Next: {
            if (!(buttons_ & kPswizbNext) || (buttons_ & kPswizbFinish)) break;
            const int32_t r = send_notify(cur, kPsnWizNext);
            if (r == -1) break;
            activate(current_ + 1, 1);
            break;
        }
        case SheetButton::Finish: {
            if (!(buttons_ & kPswizbFinish)) break;
            const int32_t r = send_notify(cur, kPsnWizFinish);
            if (r != 0) break;
            closed_ = true;
            break;
        }
        case SheetButton::Cancel: {
            const int32_t r = send_notify(cur, kPsnQueryCancel);
            if (r != 0) break;
            closed_ = true;
            cancelled_ = true;
            break;
        }
    }
    apply_posted();
}

void PropertySheet::apply_posted() {
    // Posted messages run in order once the sender returns.
    for (int guard = 0; guard < 16; ++guard) {
        if (posted_buttons_) {
            buttons_ = *posted_buttons_;
            posted_buttons_.reset();
        }
        if (posted_presses_.empty() || closed_) break;
        const SheetButton b = posted_presses_.front();
        posted_presses_.erase(posted_presses_.begin());
        press(b);
    }
    posted_presses_.clear();
}

// ---- Wizard pages ----

class WizardPage : public PageProc {
public:
    WizardPage(NetWizard& w, size_t index) : w_(w), index_(index) {}

    void init(ui::Dialog& d) override { w_.page_init(index_, d); }

    bool notify(ui::Dialog& d, int32_t code) override {
        switch (index_) {
            case 0: return w_.intro(d, code);
            case 1: return w_.provider(d, code);
            case 2: return w_.host_join(d, code);
            case 3: return w_.game_name(d, code);
            case 4: return w_.sessions(d, code);
            default: return w_.player(d, code);
        }
    }

    void command(ui::Dialog& d, uint16_t id, uint16_t code) override {
        switch (index_) {
            case 1: w_.provider_command(d, id, code); break;
            case 2: w_.host_join_command(d, id, code); break;
            case 4: w_.sessions_command(d, id, code); break;
            default: break;
        }
    }

private:
    NetWizard& w_;
    size_t index_;
};

NetWizard::NetWizard(WizardServices services) : services_(std::move(services)) {}

NetWizard::~NetWizard() = default;

std::string NetWizard::res(uint32_t index) const {
    return services_.str ? services_.str(0x80000000u | index) : std::string{};
}

void NetWizard::build(const std::array<ui::DialogTemplate, 6>& templates) {
    // 0x4435e0: memset(0x8d1da0, 0, 0x249).
    host_8d1da0_ = false;
    single_8d1da4_ = false;

    // 0x443840: the provider list, the pseudo provider first.
    provider_names_.clear();
    provider_service_index_.clear();
    provider_names_.push_back(res(kStrSinglePlayer));
    provider_service_index_.push_back(-1);
    if (services_.dp) {
        const std::vector<std::string> sp = services_.dp->providers();
        for (size_t i = sp.size(); i-- > 0;) {
            provider_names_.push_back(sp[i]);
            provider_service_index_.push_back(static_cast<int32_t>(i));
        }
    }

    const std::string title = res(kStrWizardTitle);
    pages_.clear();
    for (size_t i = 0; i < templates.size(); ++i) {
        pages_.push_back(std::make_unique<WizardPage>(*this, i));
        sheet_.add_page(templates[i], *pages_.back(), title);
    }
}

bool NetWizard::session_ready() const {
    const bool dp = services_.dp && services_.dp->created();
    return dp || single_8d1da4_;
}

void NetWizard::translate(ui::Dialog& d) {
    // 0x441bc0: 0x4418e0 for control ids 1000..1019.
    for (uint16_t id = 1000; id < 1020; ++id) {
        const ui::Control* c = d.item(id);
        if (!c) continue;
        const std::string t = d.get_text(id, 10);
        if (t.empty() || t[0] != '#') continue;
        const int32_t n = std::atoi(t.c_str() + 1);
        d.set_text(id, res(static_cast<uint32_t>(kStrWizardTitle + n)));
    }
}

void NetWizard::release_session() {
    // 0x441ae0: Release both interfaces, then zero the 0x8d1da0 block.
    if (services_.dp) services_.dp->release();
    host_8d1da0_ = false;
    single_8d1da4_ = false;
}

bool NetWizard::create_provider(uint32_t item) {
    // 0x441fc0. 0x4434b0 first; it clears the host flag but not [0x8d1da4].
    if (services_.dp) services_.dp->shutdown();
    host_8d1da0_ = false;
    const size_t index = item - 1;
    if (index < provider_service_index_.size() && provider_service_index_[index] < 0) {
        single_8d1da4_ = true;
        return true;
    }
    if (!services_.dp || index >= provider_service_index_.size()) return false;
    int32_t hr = services_.dp->create(static_cast<size_t>(provider_service_index_[index]));
    if (hr < 0) {
        if (services_.message_box) services_.message_box(2, format_hr(res(kStrNoDirectPlay1), hr));
        return false;
    }
    single_8d1da4_ = false;
    hr = services_.dp->query_interface();
    if (hr < 0) {
        if (services_.message_box) services_.message_box(2, format_hr(res(kStrNoDirectPlay2), hr));
        services_.dp->release();
        return false;
    }
    if (!services_.dp->get_caps()) {
        services_.dp->release();
        return false;
    }
    return true;
}

void NetWizard::start_enum() {
    // CreateThread(0x442df0): EnumSessions, Sleep(1000), forever.
    enum_running_ = true;
    enum_next_ms_ = 0;
    enum_due_now_ = true;
}

void NetWizard::idle(uint32_t now_ms) {
    if (!enum_running_ || !services_.dp || !session_list_dialog_) return;
    if (!enum_due_now_ && static_cast<int32_t>(now_ms - enum_next_ms_) < 0) return;
    enum_due_now_ = false;
    enum_next_ms_ = now_ms + 1000;
    ui::Dialog& d = *session_list_dialog_;
    services_.dp->enum_sessions(password_4db698_, [&](const SessionService::SessionInfo& s) { enum_callback(d, s); });
    sheet_.apply_posted();
}

void NetWizard::enum_callback(ui::Dialog& d, const SessionService::SessionInfo& s) {
    // 0x441950 (the DPESC_TIMEDOUT call returns FALSE before this point).
    const int32_t found = d.find_string_exact(kSessionList, -1, s.name);
    if (found != -1) {
        d.set_item_data(kSessionList, found, s.instance);
        return;
    }
    const int32_t i = d.add_string(kSessionList, s.name);
    if (i != -1) d.set_item_data(kSessionList, i, s.instance);
    d.focus = kSessionList;
    d.set_cur_sel(kSessionList, 0);
    ++sessions_added_4db688_;
}

void NetWizard::page_init(size_t page, ui::Dialog& d) {
    switch (page) {
        case 0:  // 0x441b9b
            translate(d);
            break;
        case 1:  // 0x441dc8
            translate(d);
            for (size_t i = 0; i < provider_names_.size(); ++i) {
                provider_sel_4dc044_ = d.add_string(kProviderList, provider_names_[i]);
                if (provider_sel_4dc044_ != -1) d.set_item_data(kProviderList, provider_sel_4dc044_, static_cast<uint32_t>(i + 1));
            }
            break;
        case 2:  // 0x4423c6
            translate(d);
            d.limit_text(kPasswordEdit, 0x10);
            break;
        case 3:  // 0x44287f
            translate(d);
            d.limit_text(kGameNameEdit, 0x20);
            d.focus = kGameNameEdit;
            break;
        case 4:  // 0x442c43
            translate(d);
            break;
        default:  // 0x44310c
            translate(d);
            d.limit_text(kPlayerNameEdit, 0x14);
            d.focus = kPlayerNameEdit;
            break;
    }
}

// 500: 0x441b30
bool NetWizard::intro(ui::Dialog& d, int32_t code) {
    if (code != kPsnSetActive) return false;
    sheet_.set_result(d, 0);
    sheet_.post_wiz_buttons(kPswizbNext);
    return true;
}

// 501: 0x441c50
bool NetWizard::provider(ui::Dialog& d, int32_t code) {
    if (code == kPsnWizNext) {
        if (provider_sel_4dc044_ == -1) {
            if (services_.message_box) services_.message_box(2, res(kStrLbErr));
            sheet_.set_result(d, -1);
            return true;
        }
        if (services_.registry) services_.registry->set_dword(kRegProvider, static_cast<uint32_t>(provider_sel_4dc044_));
        const uint32_t item = d.item_data(kProviderList, provider_sel_4dc044_);
        if (item == 0) {
            if (services_.message_box) services_.message_box(2, res(kStrBadGuid));
            sheet_.set_result(d, -1);
            return true;
        }
        if (!create_provider(item)) {
            sheet_.set_result(d, -1);
            return true;
        }
        sheet_.set_result(d, 0);
        return true;
    }
    if (code == kPsnSetActive) {
        sheet_.post_wiz_buttons(kPswizbBack | kPswizbNext);
        d.focus = kProviderList;
        d.set_cur_sel(kProviderList, 0);
        sheet_.set_result(d, 0);
        const uint32_t saved = services_.registry ? services_.registry->get_dword(kRegProvider, 0) : 0;
        d.set_cur_sel(kProviderList, static_cast<int32_t>(saved));
        provider_sel_4dc044_ = d.cur_sel(kProviderList);
        return true;
    }
    return false;
}

void NetWizard::provider_command(ui::Dialog& d, uint16_t id, uint16_t code) {
    if (id != kProviderList) return;
    if (code == ui::kLbnSelChange) {
        provider_sel_4dc044_ = d.cur_sel(kProviderList);
    } else if (code == ui::kLbnDblClk) {
        provider_sel_4dc044_ = d.cur_sel(kProviderList);
        sheet_.post_press(SheetButton::Next);
    }
}

// 502: 0x442190
bool NetWizard::host_join(ui::Dialog& d, int32_t code) {
    switch (code) {
        case kPsnQueryCancel:
        case kPsnWizBack:
            release_session();
            return true;
        case kPsnWizNext: {
            password_4db698_ = d.get_text(kPasswordEdit, 0x10);
            if (services_.registry) services_.registry->set_string(kRegPassword, password_4db698_);
            if (d.get_check(kConnectRadio) == 1) {
                host_8d1da0_ = false;
                if (services_.registry) services_.registry->set_dword(kRegQuickCreate, 0);
            } else {
                if (services_.registry) services_.registry->set_dword(kRegQuickCreate, 1);
                host_8d1da0_ = true;
            }
            return true;
        }
        case kPsnSetActive: {
            if (single_8d1da4_) {
                sheet_.set_result(d, -1);
                host_8d1da0_ = true;
                return true;
            }
            password_4db698_ = services_.registry ? services_.registry->get_string(kRegPassword, 0x10, "") : std::string{};
            sheet_.set_result(d, 0);
            d.set_text(kPasswordEdit, password_4db698_);
            sheet_.post_wiz_buttons(kPswizbBack | kPswizbNext);
            const uint32_t quick = services_.registry ? services_.registry->get_dword(kRegQuickCreate, 0) : 0;
            if (quick == 1) {
                d.set_check(kConnectRadio, 0);
                d.set_check(kCreateRadio, 1);
                d.set_text(kHostJoinHint, res(kStrCreateHint));
            } else {
                d.set_check(kConnectRadio, 1);
                d.set_check(kCreateRadio, 0);
                d.set_text(kHostJoinHint, res(kStrConnectHint));
            }
            return true;
        }
        default:
            return false;
    }
}

void NetWizard::host_join_command(ui::Dialog& d, uint16_t id, uint16_t code) {
    if (code != ui::kBnClicked) return;
    if (id == kCreateRadio) {
        d.set_check(kConnectRadio, 0);
        d.set_check(kCreateRadio, 1);
        d.set_text(kHostJoinHint, res(kStrCreateHint));
    } else if (id == kConnectRadio) {
        d.set_check(kConnectRadio, 1);
        d.set_check(kCreateRadio, 0);
        d.set_text(kHostJoinHint, res(kStrConnectHint));
    }
}

// 503: 0x442620
bool NetWizard::game_name(ui::Dialog& d, int32_t code) {
    switch (code) {
        case kPsnQueryCancel:
            release_session();
            return true;
        case kPsnWizNext: {
            host_8d1da0_ = true;
            const std::string name = d.get_text(kGameNameEdit, 0x20);
            if (name.empty()) {
                if (services_.message_box) services_.message_box(0, res(kStrEnterName));
                d.focus = kGameNameEdit;
                sheet_.set_result(d, -1);
                return true;
            }
            if (services_.registry) services_.registry->set_string(kRegGameName, name);
            const int32_t hr = services_.dp ? services_.dp->open_create(name, password_4db698_) : -1;
            if (hr < 0) {
                if (services_.message_box) services_.message_box(1, format_hr(res(kStrCreateSession), hr));
                sheet_.post_press(SheetButton::Back);
                sheet_.set_result(d, -1);
                return true;
            }
            sheet_.set_result(d, 0);
            return true;
        }
        case kPsnSetActive:
            if (host_8d1da0_ && !single_8d1da4_) {
                sheet_.post_wiz_buttons(kPswizbBack | kPswizbNext);
                const std::string name = services_.registry ? services_.registry->get_string(kRegGameName, 0x20, "") : std::string{};
                d.set_text(kGameNameEdit, name);
                return true;
            }
            sheet_.set_result(d, -1);
            return true;
        default:
            return false;
    }
}

// 504: 0x442910
bool NetWizard::sessions(ui::Dialog& d, int32_t code) {
    switch (code) {
        case kPsnQueryCancel:
            kill_enum();
            release_session();
            return true;
        case kPsnWizNext: {
            session_sel_4c2c70_ = d.cur_sel(kSessionList);
            if (session_sel_4c2c70_ == -1) {
                sheet_.set_result(d, -1);
                return true;
            }
            const uint32_t instance = d.item_data(kSessionList, session_sel_4c2c70_);
            const int32_t hr = services_.dp ? services_.dp->open_join(instance, password_4db698_) : -1;
            if (hr < 0) {
                if (services_.message_box) {
                    if (hr == kDpErrUnavailable) {
                        services_.message_box(0, res(kStrPasswordOrFull));
                    } else {
                        services_.message_box(1, format_hr(res(kStrOpenSession), hr));
                    }
                }
                sheet_.set_result(d, -1);
                return true;
            }
            kill_enum();
            sheet_.set_result(d, 0);
            return true;
        }
        case kPsnWizBack:
            kill_enum();
            return true;
        case kPsnSetActive:
            if (host_8d1da0_) {
                sheet_.set_result(d, -1);
                return true;
            }
            sessions_added_4db688_ = 0;
            sheet_.post_wiz_buttons(kPswizbBack | kPswizbNext);
            d.reset_content(kSessionList);
            d.focus = kSessionList;
            kill_enum();
            session_list_dialog_ = &d;
            start_enum();
            return true;
        default:
            return false;
    }
}

void NetWizard::sessions_command(ui::Dialog& d, uint16_t id, uint16_t code) {
    if (id != kSessionList || code < 1 || code > 2) return;
    session_sel_4c2c70_ = d.cur_sel(kSessionList);
    if (code == ui::kLbnDblClk) sheet_.post_press(SheetButton::Next);
}

// 505: 0x442ea0
bool NetWizard::player(ui::Dialog& d, int32_t code) {
    switch (code) {
        case kPsnQueryCancel:
            release_session();
            return true;
        case kPsnWizFinish: {
            player_name_8d1d60_ = d.get_text(kPlayerNameEdit, 0x34);
            if (player_name_8d1d60_.empty()) {
                if (services_.message_box) services_.message_box(0, res(kStrEnterName));
                d.focus = kPlayerNameEdit;
                sheet_.set_result(d, -1);
                return true;
            }
            if (services_.registry) services_.registry->set_string(kRegPlayerName, player_name_8d1d60_);
            if (single_8d1da4_) {
                sheet_.set_result(d, 0);
                return true;
            }
            int32_t hr = -1;
            if (services_.dp) {
                for (int tries = 0;;) {
                    hr = services_.dp->create_player(player_name_8d1d60_, host_8d1da0_);
                    if (hr == 0) break;
                    if (hr != kDpErrCantAddPlayer && hr != kDpErrCantCreatePlayer) break;
                    // Sleep(25)
                    if (++tries >= 10) break;
                }
            }
            if (hr < 0) {
                if (services_.message_box) services_.message_box(2, format_hr(res(kStrCreatePlayer), hr));
                sheet_.post_press(SheetButton::Cancel);
                sheet_.set_result(d, -1);
                return true;
            }
            sheet_.set_result(d, 0);
            return true;
        }
        case kPsnWizBack:
            if (services_.dp && services_.dp->created()) services_.dp->close();
            return true;
        case kPsnSetActive: {
            sheet_.post_wiz_buttons(kPswizbBack | kPswizbFinish);
            player_name_8d1d60_ = services_.registry ? services_.registry->get_string(kRegPlayerName, 0x34, "") : std::string{};
            d.set_text(kPlayerNameEdit, player_name_8d1d60_);
            return true;
        }
        default:
            return false;
    }
}

}  // namespace ww2::net
