#pragma once

// The multiplayer setup wizard ("DreamForge Wizard", built by 0x4435e0): a
// PropertySheetA wizard of dialogs 500..505 with the page procedures
// 0x441b30, 0x441c50, 0x442190, 0x442620, 0x442910 and 0x442ea0. DirectPlay
// and the registry are reached through interfaces; the port supplies its
// own session service in their place.

#include "core/netplay/dialog.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ww2::net {

// The DirectPlay calls the wizard makes (IDirectPlay2A on a service provider).
// HRESULT values follow DirectPlay: 0 is success, negative is an error.
class SessionService {
public:
    struct SessionInfo {
        std::string name;
        uint32_t instance = 0;   // guidInstance
    };
    virtual ~SessionService() = default;
    // DirectPlayEnumerateA, in callback order.
    virtual std::vector<std::string> providers() = 0;
    // The three steps of 0x441fc0: DirectPlayCreate (IDirectPlay),
    // QueryInterface(IID_IDirectPlay2A), and 0x4420d0's GetCaps.
    virtual int32_t create(size_t provider) = 0;
    virtual int32_t query_interface() = 0;
    virtual bool get_caps() = 0;
    virtual bool created() const = 0;                 // [0x8d1d24] != 0
    // Release of both interfaces without Close (0x441ae0).
    virtual void release() = 0;
    // 0x4434b0: the full network shutdown (Close, Release, buffers, roster).
    virtual void shutdown() = 0;
    // Open(DPOPEN_CREATE) with dwFlags 0x44.
    virtual int32_t open_create(const std::string& name, const std::string& password) = 0;
    // One EnumSessions(DPENUMSESSIONS_AVAILABLE) call; the callback gets each
    // session found (the port delivers replies that arrived since the last call).
    virtual void enum_sessions(const std::string& password, const std::function<void(const SessionInfo&)>& cb) = 0;
    // Open(DPOPEN_JOIN).
    virtual int32_t open_join(uint32_t instance, const std::string& password) = 0;
    // CreatePlayer with long name "H" (host) or "P", retried like 0x442fa3.
    virtual int32_t create_player(const std::string& short_name, bool host) = 0;
    virtual void close() = 0;                         // IDirectPlay2::Close
};

// HKLM\Software\Strategic Simulations Inc.\War Wind 2\1.0
class Registry {
public:
    virtual ~Registry() = default;
    virtual uint32_t get_dword(const std::string& name, uint32_t def) = 0;
    virtual void set_dword(const std::string& name, uint32_t v) = 0;
    virtual std::string get_string(const std::string& name, size_t size, const std::string& def) = 0;
    virtual void set_string(const std::string& name, const std::string& v) = 0;
};

// DPERR_UNAVAILABLE, which the session page reports as "password protected
// or full"; DPERR_TIMEOUT.
constexpr int32_t kDpErrUnavailable = static_cast<int32_t>(0x887700fau);
constexpr int32_t kDpErrTimeout = static_cast<int32_t>(0x887700f0u);
constexpr int32_t kDpErrGeneric = static_cast<int32_t>(0x80004005u);

// ---- Property sheet (comctl32 wizard mode) ----

class PropertySheet;

class PageProc : public ui::DialogProc {
public:
    // WM_NOTIFY with a PSN_* code. Returns the dialog procedure's return
    // value; when true the sheet reads the page's DWL_MSGRESULT.
    virtual bool notify(ui::Dialog& d, int32_t code) = 0;
    PropertySheet* sheet = nullptr;
};

constexpr int32_t kPsnSetActive = -200;
constexpr int32_t kPsnWizBack = -206;
constexpr int32_t kPsnWizNext = -207;
constexpr int32_t kPsnWizFinish = -208;
constexpr int32_t kPsnQueryCancel = -209;
constexpr uint32_t kPswizbBack = 1, kPswizbNext = 2, kPswizbFinish = 4, kPswizbDisabledFinish = 8;
enum class SheetButton { Back = 0, Next = 1, Finish = 2, Cancel = 5 };  // PSBTN_*

class PropertySheet {
public:
    struct Page {
        ui::DialogTemplate tmpl;
        PageProc* proc = nullptr;
        std::string title;                // PSP_USETITLE
        std::unique_ptr<ui::Dialog> dialog;   // created on first activation
        // DWL_MSGRESULT. DefDlgProc zeroes it before calling the dialog
        // procedure (as Wine's DefDlgProcA does; inferred for Windows 95).
        int32_t msg_result = 0;
    };

    void add_page(ui::DialogTemplate tmpl, PageProc& proc, std::string title);
    void start();                         // creates and activates page 0
    void press(SheetButton b);            // a click on one of the sheet's buttons
    // PSM_PRESSBUTTON. The press is queued and handled after the sending
    // procedure returns; for the pages here the outcome is the same as
    // comctl32's handling (inferred).
    void post_press(SheetButton b) { posted_presses_.push_back(b); }
    void post_wiz_buttons(uint32_t flags) { posted_buttons_ = flags; }  // PostMessage(PSM_SETWIZBUTTONS)
    void apply_posted();                  // runs queued posts (message loop)

    // DWL_MSGRESULT of the page being notified.
    void set_result(ui::Dialog& d, int32_t v);

    bool closed() const { return closed_; }
    bool cancelled() const { return cancelled_; }
    int32_t current() const { return current_; }
    Page& page(size_t i) { return pages_[i]; }
    size_t page_count() const { return pages_.size(); }
    ui::Dialog* current_dialog() { return current_ >= 0 ? pages_[static_cast<size_t>(current_)].dialog.get() : nullptr; }
    uint32_t wiz_buttons() const { return buttons_; }

private:
    int32_t send_notify(size_t index, int32_t code);
    bool activate(int32_t index, int32_t direction);  // PSN_SETACTIVE, skipping pages that return -1

    std::vector<Page> pages_;
    int32_t current_ = -1;
    uint32_t buttons_ = 0;
    std::optional<uint32_t> posted_buttons_;
    std::vector<SheetButton> posted_presses_;
    bool closed_ = false;
    bool cancelled_ = false;
};

// ---- The wizard ----

struct WizardServices {
    std::function<std::string(uint32_t)> str;                            // RES.000 (0x448df0)
    std::function<void(int32_t level, const std::string& text)> message_box;  // 0x448680
    SessionService* dp = nullptr;
    Registry* registry = nullptr;
};

class NetWizard {
public:
    static constexpr uint16_t kFirstPage = 500;

    explicit NetWizard(WizardServices services);
    ~NetWizard();

    // 0x4435e0 up to PropertySheetA: builds the six pages. `templates` are
    // dialogs 500..505.
    void build(const std::array<ui::DialogTemplate, 6>& templates);
    PropertySheet& sheet() { return sheet_; }

    // The EnumSessions thread 0x442df0: one EnumSessions call every 1000 ms
    // while it runs. The caller owns the clock.
    void idle(uint32_t now_ms);

    // After PropertySheetA returned: whether 0x4435e0 goes on to the lobby
    // (!(no interface && not single player)).
    bool session_ready() const;
    bool hosting() const { return host_8d1da0_; }
    bool single_player() const { return single_8d1da4_; }
    const std::string& player_name() const { return player_name_8d1d60_; }

private:
    friend class WizardPage;
    std::string res(uint32_t index) const;
    void translate(ui::Dialog& d);                 // 0x441bc0
    void release_session();                        // 0x441ae0
    bool create_provider(uint32_t item);           // 0x441fc0
    void start_enum();
    void kill_enum() { enum_running_ = false; }    // 0x442e70
    void enum_callback(ui::Dialog& d, const SessionService::SessionInfo& s);  // 0x441950

    // Page procedures: WM_INITDIALOG of page `page` (0..5), then the
    // WM_NOTIFY and WM_COMMAND handlers.
    void page_init(size_t page, ui::Dialog& d);
    bool intro(ui::Dialog& d, int32_t code);
    bool provider(ui::Dialog& d, int32_t code);
    void provider_command(ui::Dialog& d, uint16_t id, uint16_t code);
    bool host_join(ui::Dialog& d, int32_t code);
    void host_join_command(ui::Dialog& d, uint16_t id, uint16_t code);
    bool game_name(ui::Dialog& d, int32_t code);
    bool sessions(ui::Dialog& d, int32_t code);
    void sessions_command(ui::Dialog& d, uint16_t id, uint16_t code);
    bool player(ui::Dialog& d, int32_t code);

    WizardServices services_;
    PropertySheet sheet_;
    std::vector<std::unique_ptr<PageProc>> pages_;

    // Globals of the 0x8d1da0 block and the wizard.
    bool host_8d1da0_ = false;
    bool single_8d1da4_ = false;
    std::string password_4db698_;
    std::string player_name_8d1d60_;
    int32_t provider_sel_4dc044_ = -1;
    int32_t session_sel_4c2c70_ = -1;
    uint8_t sessions_added_4db688_ = 0;
    // The list 0x4c2c6c, head first: the "Single Player" pseudo provider,
    // then the DirectPlayEnumerate callbacks in reverse order (each is
    // prepended). Item data is the list index + 1 (the GUID pointer).
    std::vector<std::string> provider_names_;
    std::vector<int32_t> provider_service_index_;   // -1 for the pseudo provider
    bool enum_running_ = false;
    uint32_t enum_next_ms_ = 0;
    bool enum_due_now_ = false;     // the thread's first EnumSessions runs at once
    ui::Dialog* session_list_dialog_ = nullptr;
};

}  // namespace ww2::net
