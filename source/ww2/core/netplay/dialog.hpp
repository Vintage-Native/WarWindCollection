#pragma once

// Win32 dialog emulation for the multiplayer setup screens. WARWIND2.EXE
// shows its multiplayer wizard (dialogs 500-505 in a PropertySheetA) and the
// lobby (dialog 607) as native Windows dialogs. Their layouts are read from
// the executable's own DLGTEMPLATE resources, and the original dialog
// procedures (ported separately) drive this control model through the same
// operations they perform with SendDlgItemMessageA, SetDlgItemTextA,
// EnableWindow and EndDialog. Presentation lives in the SDL layer.

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ww2::ui {

// ---- Resources ----

enum class ControlClass : uint8_t { Button, Edit, Static, ListBox, ScrollBar, ComboBox, Other };

struct DialogItemTemplate {
    uint16_t id = 0;
    uint32_t style = 0;
    uint32_t ex_style = 0;
    int16_t x = 0, y = 0, cx = 0, cy = 0;  // dialog units
    ControlClass cls = ControlClass::Other;
    std::string class_name;                // when not a predefined atom
    std::string text;                      // ANSI (code page 1252 bytes)
    std::optional<uint16_t> text_ordinal;  // 0xffff-prefixed title (icon or bitmap id)
};

struct DialogTemplate {
    uint32_t style = 0;
    uint32_t ex_style = 0;
    int16_t x = 0, y = 0, cx = 0, cy = 0;
    std::string caption;
    uint16_t point_size = 0;
    std::string font_face;
    std::vector<DialogItemTemplate> items;
};

// DIB resource (RT_BITMAP), palette as RGB triples.
struct BitmapResource {
    int32_t width = 0;
    int32_t height = 0;
    uint16_t bit_count = 0;
    std::vector<uint8_t> palette_rgb;  // 3 bytes per entry
    std::vector<uint8_t> pixels;       // top-down, one index per pixel (8-bit only)
};

// Reads resources from the PE file image (the user's WARWIND2.EXE).
std::optional<DialogTemplate> load_dialog_template(std::span<const uint8_t> pe, uint16_t id);
std::optional<BitmapResource> load_bitmap_resource(std::span<const uint8_t> pe, const std::string& name);

// ---- Control model ----

// Window styles and notifications used by the ported procedures.
constexpr uint32_t kWsDisabled = 0x08000000;
constexpr uint32_t kWsVisible = 0x10000000;
constexpr uint32_t kWsGroup = 0x00020000;
constexpr uint32_t kWsTabStop = 0x00010000;
constexpr uint16_t kBnClicked = 0;
constexpr uint16_t kCbnSelChange = 1;
constexpr uint16_t kCbnDropDown = 7;
constexpr uint16_t kCbnCloseUp = 8;
constexpr uint16_t kCbnSelEndOk = 9;
constexpr uint16_t kLbnSelChange = 1;
constexpr uint16_t kLbnDblClk = 2;
constexpr uint16_t kEnChange = 0x300;
constexpr int32_t kCbErr = -1;
constexpr uint16_t kIdOk = 1;
constexpr uint16_t kIdCancel = 2;

struct Control {
    DialogItemTemplate tmpl;
    std::string text;
    bool enabled = true;
    bool visible = true;
    int32_t check = 0;                      // BM_GETCHECK
    std::vector<std::string> items;         // list box / combo box strings
    std::vector<uint32_t> item_data;        // CB_SETITEMDATA / LB_SETITEMDATA
    int32_t cur_sel = kCbErr;
    int32_t top_index = 0;
    uint32_t text_limit = 0;                // EM_LIMITTEXT / CB_LIMITTEXT, 0 = default
    bool modified = false;                  // EM_GETMODIFY: set by typing, cleared by WM_SETTEXT

    uint32_t base_style() const { return tmpl.style & 0xf; }
    bool sorted() const;                    // CBS_SORT / LBS_SORT
};

class Dialog;

// What a dialog procedure handles. Each ported procedure overrides the
// window messages its original handles.
class DialogProc {
public:
    virtual ~DialogProc() = default;
    virtual void init(Dialog&) {}                                     // WM_INITDIALOG
    virtual void command(Dialog&, uint16_t /*id*/, uint16_t /*code*/) {}  // WM_COMMAND
    virtual void timer(Dialog&, uint32_t /*timer_id*/) {}             // WM_TIMER
};

class Dialog {
public:
    Dialog(DialogTemplate tmpl, DialogProc& proc);

    // Creates the controls and sends WM_INITDIALOG.
    void create();

    const DialogTemplate& tmpl() const { return tmpl_; }
    std::vector<Control>& controls() { return controls_; }
    const std::vector<Control>& controls() const { return controls_; }
    Control* item(uint16_t id);
    const Control* item(uint16_t id) const;

    // ---- Operations the procedures perform ----
    void set_text(uint16_t id, const std::string& s);            // SetDlgItemTextA / WM_SETTEXT
    std::string get_text(uint16_t id) const;                      // GetDlgItemTextA (no truncation)
    std::string get_text(uint16_t id, int32_t buffer_size) const; // with a buffer of that many bytes
    void set_int(uint16_t id, uint32_t value, bool is_signed);    // SetDlgItemInt
    void enable(uint16_t id, bool on);                            // EnableWindow
    void show(uint16_t id, bool on);                              // ShowWindow
    void set_check(uint16_t id, int32_t state);                   // BM_SETCHECK / CheckDlgButton
    int32_t get_check(uint16_t id) const;                         // BM_GETCHECK
    void limit_text(uint16_t id, uint32_t limit);                 // EM_LIMITTEXT / CB_LIMITTEXT
    bool get_modify(uint16_t id) const;                           // EM_GETMODIFY
    void set_modify(uint16_t id, bool on);                        // EM_SETMODIFY

    // Combo and list boxes (CB_* and LB_* behave the same here).
    int32_t add_string(uint16_t id, const std::string& s);       // CB_ADDSTRING / LB_ADDSTRING
    int32_t insert_string(uint16_t id, int32_t index, const std::string& s);
    int32_t delete_string(uint16_t id, int32_t index);
    void reset_content(uint16_t id);
    int32_t count(uint16_t id) const;
    int32_t cur_sel(uint16_t id) const;
    int32_t set_cur_sel(uint16_t id, int32_t index);              // returns kCbErr when out of range
    std::string item_text(uint16_t id, int32_t index) const;      // CB_GETLBTEXT / LB_GETTEXT
    uint32_t item_data(uint16_t id, int32_t index) const;         // returns kCbErr as uint32 when out of range
    int32_t set_item_data(uint16_t id, int32_t index, uint32_t data);
    int32_t find_string_exact(uint16_t id, int32_t start, const std::string& s) const;

    void end(int32_t result);                                     // EndDialog
    bool ended() const { return result_.has_value(); }
    std::optional<int32_t> result() const { return result_; }

    void set_timer(uint32_t timer_id, uint32_t interval_ms);
    void kill_timer(uint32_t timer_id);
    // Delivers WM_TIMER for every timer that is due. The caller owns the clock.
    void run_timers(uint32_t now_ms);

    // ---- User input, as Windows would turn it into notifications ----
    void click_button(uint16_t id);                               // push, check box, radio button
    void choose_item(uint16_t id, int32_t index);                 // combo drop-down pick or list click
    void double_click_item(uint16_t id, int32_t index);
    void type_text(uint16_t id, const std::string& s);            // replaces an edit control's text
    void press_enter();                                           // default push button
    void press_escape();                                          // IDCANCEL
    void notify(uint16_t id, uint16_t code) { proc_.command(*this, id, code); }

    // Focus (for keyboard input in the view).
    std::optional<uint16_t> focus;
    // Window text of the dialog itself (SetWindowTextA(hDlg, ...)).
    std::string caption;

private:
    struct Timer { uint32_t id; uint32_t interval; uint32_t next; bool armed; };
    DialogTemplate tmpl_;
    DialogProc& proc_;
    std::vector<Control> controls_;
    std::optional<int32_t> result_;
    std::vector<Timer> timers_;
    uint32_t last_now_ = 0;
};

// Case-insensitive compare used for sorted list and combo boxes.
int compare_list_strings(const std::string& a, const std::string& b);

}  // namespace ww2::ui
