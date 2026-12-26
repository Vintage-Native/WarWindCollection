#include "core/netplay/dialog.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace ww2::ui {
namespace {

uint16_t rd16(std::span<const uint8_t> b, size_t o) {
    return o + 2 <= b.size() ? static_cast<uint16_t>(b[o] | (b[o + 1] << 8)) : 0;
}
uint32_t rd32(std::span<const uint8_t> b, size_t o) {
    return o + 4 <= b.size() ? static_cast<uint32_t>(b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) : 0;
}

struct Pe {
    std::span<const uint8_t> b;
    struct Section { uint32_t va, vsize, raw, rsize; };
    std::vector<Section> sections;
    uint32_t res_rva = 0;

    explicit Pe(std::span<const uint8_t> bytes) : b(bytes) {
        if (b.size() < 0x40) return;
        uint32_t pe = rd32(b, 0x3c);
        if (rd32(b, pe) != 0x4550) return;
        uint16_t nsec = rd16(b, pe + 6);
        uint16_t opt = rd16(b, pe + 20);
        res_rva = rd32(b, pe + 24 + 96 + 2 * 8);
        size_t tab = pe + 24 + opt;
        for (uint16_t i = 0; i < nsec; ++i) {
            size_t s = tab + 40u * i;
            sections.push_back({rd32(b, s + 12), rd32(b, s + 8), rd32(b, s + 20), rd32(b, s + 16)});
        }
    }
    std::optional<size_t> off(uint32_t rva) const {
        for (const auto& s : sections) {
            uint32_t span = std::max(s.vsize, s.rsize);
            if (rva >= s.va && rva < s.va + span && rva - s.va < s.rsize) return s.raw + (rva - s.va);
        }
        return std::nullopt;
    }
    std::string name_at(size_t o) const {
        uint16_t n = rd16(b, o);
        std::string s;
        for (uint16_t i = 0; i < n; ++i) s.push_back(static_cast<char>(rd16(b, o + 2 + 2u * i) & 0xff));
        return s;
    }
    // Finds the data entry (first language) for type/id or type/name.
    std::optional<std::pair<size_t, uint32_t>> find(uint16_t type, std::optional<uint16_t> id, const std::string& name) const {
        auto base = off(res_rva);
        if (!res_rva || !base) return std::nullopt;
        auto lookup = [&](size_t dir, auto&& match) -> std::optional<uint32_t> {
            uint16_t named = rd16(b, dir + 12), ids = rd16(b, dir + 14);
            for (uint32_t i = 0; i < uint32_t(named) + ids; ++i) {
                uint32_t nm = rd32(b, dir + 16 + 8 * i), o = rd32(b, dir + 20 + 8 * i);
                if (match(nm)) return o;
            }
            return std::nullopt;
        };
        auto t = lookup(*base, [&](uint32_t nm) { return !(nm & 0x80000000u) && nm == type; });
        if (!t || !(*t & 0x80000000u)) return std::nullopt;
        auto n = lookup(*base + (*t & 0x7fffffffu), [&](uint32_t nm) {
            if (id) return !(nm & 0x80000000u) && nm == *id;
            if (!(nm & 0x80000000u)) return false;
            std::string s = name_at(*base + (nm & 0x7fffffffu));
            return compare_list_strings(s, name) == 0;
        });
        if (!n || !(*n & 0x80000000u)) return std::nullopt;
        auto l = lookup(*base + (*n & 0x7fffffffu), [](uint32_t) { return true; });
        if (!l || (*l & 0x80000000u)) return std::nullopt;
        uint32_t data_rva = rd32(b, *base + *l), size = rd32(b, *base + *l + 4);
        auto d = off(data_rva);
        if (!d || *d + size > b.size()) return std::nullopt;
        return std::make_pair(*d, size);
    }
};

// sz_Or_Ord: 0x0000 empty, 0xffff + ordinal, or a NUL-terminated UTF-16 string.
size_t read_sz_or_ord(std::span<const uint8_t> b, size_t o, std::string& text, std::optional<uint16_t>& ordinal) {
    uint16_t w = rd16(b, o);
    if (w == 0xffff) {
        ordinal = rd16(b, o + 2);
        return o + 4;
    }
    while (o + 2 <= b.size()) {
        uint16_t c = rd16(b, o);
        o += 2;
        if (c == 0) break;
        text.push_back(static_cast<char>(c <= 0xff ? c : '?'));
    }
    return o;
}

}  // namespace

int compare_list_strings(const std::string& a, const std::string& b) {
    size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        int ca = std::tolower(static_cast<unsigned char>(a[i]));
        int cb = std::tolower(static_cast<unsigned char>(b[i]));
        if (ca != cb) return ca < cb ? -1 : 1;
    }
    if (a.size() == b.size()) return 0;
    return a.size() < b.size() ? -1 : 1;
}

std::optional<DialogTemplate> load_dialog_template(std::span<const uint8_t> pe_bytes, uint16_t id) {
    Pe pe(pe_bytes);
    auto found = pe.find(5, id, {});
    if (!found) return std::nullopt;
    auto b = pe_bytes.subspan(found->first, found->second);
    DialogTemplate t;
    bool ex = rd16(b, 0) == 1 && rd16(b, 2) == 0xffff;
    size_t o;
    uint16_t count;
    if (ex) {
        t.ex_style = rd32(b, 8);
        t.style = rd32(b, 12);
        count = rd16(b, 16);
        t.x = static_cast<int16_t>(rd16(b, 18)); t.y = static_cast<int16_t>(rd16(b, 20));
        t.cx = static_cast<int16_t>(rd16(b, 22)); t.cy = static_cast<int16_t>(rd16(b, 24));
        o = 26;
    } else {
        t.style = rd32(b, 0);
        t.ex_style = rd32(b, 4);
        count = rd16(b, 8);
        t.x = static_cast<int16_t>(rd16(b, 10)); t.y = static_cast<int16_t>(rd16(b, 12));
        t.cx = static_cast<int16_t>(rd16(b, 14)); t.cy = static_cast<int16_t>(rd16(b, 16));
        o = 18;
    }
    std::string menu, cls;
    std::optional<uint16_t> ord;
    o = read_sz_or_ord(b, o, menu, ord);
    o = read_sz_or_ord(b, o, cls, ord);
    ord.reset();
    o = read_sz_or_ord(b, o, t.caption, ord);
    if (t.style & 0x40) {  // DS_SETFONT
        t.point_size = rd16(b, o);
        o += ex ? 6 : 2;
        o = read_sz_or_ord(b, o, t.font_face, ord);
    }
    for (uint16_t i = 0; i < count; ++i) {
        o = (o + 3) & ~size_t(3);
        DialogItemTemplate it;
        if (ex) {
            it.ex_style = rd32(b, o + 4);
            it.style = rd32(b, o + 8);
            it.x = static_cast<int16_t>(rd16(b, o + 12)); it.y = static_cast<int16_t>(rd16(b, o + 14));
            it.cx = static_cast<int16_t>(rd16(b, o + 16)); it.cy = static_cast<int16_t>(rd16(b, o + 18));
            it.id = static_cast<uint16_t>(rd32(b, o + 20));
            o += 24;
        } else {
            it.style = rd32(b, o);
            it.ex_style = rd32(b, o + 4);
            it.x = static_cast<int16_t>(rd16(b, o + 8)); it.y = static_cast<int16_t>(rd16(b, o + 10));
            it.cx = static_cast<int16_t>(rd16(b, o + 12)); it.cy = static_cast<int16_t>(rd16(b, o + 14));
            it.id = rd16(b, o + 16);
            o += 18;
        }
        std::optional<uint16_t> class_atom;
        o = read_sz_or_ord(b, o, it.class_name, class_atom);
        if (class_atom) {
            switch (*class_atom) {
            case 0x80: it.cls = ControlClass::Button; break;
            case 0x81: it.cls = ControlClass::Edit; break;
            case 0x82: it.cls = ControlClass::Static; break;
            case 0x83: it.cls = ControlClass::ListBox; break;
            case 0x84: it.cls = ControlClass::ScrollBar; break;
            case 0x85: it.cls = ControlClass::ComboBox; break;
            default: break;
            }
        } else {
            std::string n = it.class_name;
            for (auto& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (n == "button") it.cls = ControlClass::Button;
            else if (n == "edit") it.cls = ControlClass::Edit;
            else if (n == "static") it.cls = ControlClass::Static;
            else if (n == "listbox") it.cls = ControlClass::ListBox;
            else if (n == "scrollbar") it.cls = ControlClass::ScrollBar;
            else if (n == "combobox") it.cls = ControlClass::ComboBox;
        }
        o = read_sz_or_ord(b, o, it.text, it.text_ordinal);
        uint16_t extra = rd16(b, o);
        o += 2 + extra;
        t.items.push_back(std::move(it));
    }
    return t;
}

std::optional<BitmapResource> load_bitmap_resource(std::span<const uint8_t> pe_bytes, const std::string& name) {
    Pe pe(pe_bytes);
    auto found = pe.find(2, std::nullopt, name);
    if (!found) return std::nullopt;
    auto b = pe_bytes.subspan(found->first, found->second);
    uint32_t header = rd32(b, 0);
    BitmapResource bmp;
    bmp.width = static_cast<int32_t>(rd32(b, 4));
    int32_t h = static_cast<int32_t>(rd32(b, 8));
    bmp.bit_count = rd16(b, 14);
    if (bmp.bit_count != 8 || bmp.width <= 0 || h == 0) return std::nullopt;
    uint32_t used = rd32(b, 32);
    if (used == 0) used = 256;
    size_t pal = header;
    for (uint32_t i = 0; i < used; ++i) {  // RGBQUAD: blue, green, red, reserved
        bmp.palette_rgb.push_back(pal + 4 * i + 2 < b.size() ? b[pal + 4 * i + 2] : 0);
        bmp.palette_rgb.push_back(pal + 4 * i + 1 < b.size() ? b[pal + 4 * i + 1] : 0);
        bmp.palette_rgb.push_back(pal + 4 * i < b.size() ? b[pal + 4 * i] : 0);
    }
    bool bottom_up = h > 0;
    bmp.height = bottom_up ? h : -h;
    size_t stride = (static_cast<size_t>(bmp.width) + 3) & ~size_t(3);
    size_t bits = pal + 4u * used;
    if (bits + stride * static_cast<size_t>(bmp.height) > b.size()) return std::nullopt;
    bmp.pixels.resize(static_cast<size_t>(bmp.width) * static_cast<size_t>(bmp.height));
    for (int32_t y = 0; y < bmp.height; ++y) {
        size_t src = bits + stride * static_cast<size_t>(bottom_up ? bmp.height - 1 - y : y);
        std::copy_n(b.begin() + static_cast<std::ptrdiff_t>(src), bmp.width,
                    bmp.pixels.begin() + static_cast<std::ptrdiff_t>(y) * bmp.width);
    }
    return bmp;
}

// ---- Control model ----

bool Control::sorted() const {
    if (tmpl.cls == ControlClass::ComboBox) return (tmpl.style & 0x100) != 0;  // CBS_SORT
    if (tmpl.cls == ControlClass::ListBox) return (tmpl.style & 0x2) != 0;     // LBS_SORT
    return false;
}

Dialog::Dialog(DialogTemplate tmpl, DialogProc& proc) : tmpl_(std::move(tmpl)), proc_(proc) {}

void Dialog::create() {
    controls_.clear();
    caption = tmpl_.caption;
    for (const auto& it : tmpl_.items) {
        Control c;
        c.tmpl = it;
        c.text = it.text;
        c.enabled = (it.style & kWsDisabled) == 0;
        c.visible = (it.style & kWsVisible) != 0;
        controls_.push_back(std::move(c));
    }
    for (const auto& c : controls_) {
        if (c.enabled && c.visible && (c.tmpl.style & kWsTabStop)) { focus = c.tmpl.id; break; }
    }
    proc_.init(*this);
}

Control* Dialog::item(uint16_t id) {
    for (auto& c : controls_) if (c.tmpl.id == id) return &c;
    return nullptr;
}
const Control* Dialog::item(uint16_t id) const {
    for (const auto& c : controls_) if (c.tmpl.id == id) return &c;
    return nullptr;
}

void Dialog::set_text(uint16_t id, const std::string& s) {
    Control* c = item(id);
    if (!c) return;
    if (c->tmpl.cls == ControlClass::ComboBox) {
        // WM_SETTEXT on a drop-down list only selects a matching item.
        if ((c->tmpl.style & 3) == 3) {
            int32_t i = find_string_exact(id, -1, s);
            if (i != kCbErr) c->cur_sel = i;
            return;
        }
    }
    c->text = s;
    if (c->tmpl.cls == ControlClass::Edit) {
        if (c->text_limit && c->text.size() > c->text_limit) c->text.resize(c->text_limit);
        c->modified = false;
        proc_.command(*this, id, kEnChange);
    }
}

bool Dialog::get_modify(uint16_t id) const {
    const Control* c = item(id);
    return c && c->modified;
}

void Dialog::set_modify(uint16_t id, bool on) {
    if (Control* c = item(id)) c->modified = on;
}

std::string Dialog::get_text(uint16_t id) const {
    const Control* c = item(id);
    if (!c) return {};
    if (c->tmpl.cls == ControlClass::ComboBox && (c->tmpl.style & 3) == 3)
        return c->cur_sel >= 0 && c->cur_sel < static_cast<int32_t>(c->items.size()) ? c->items[static_cast<size_t>(c->cur_sel)] : std::string{};
    return c->text;
}

std::string Dialog::get_text(uint16_t id, int32_t buffer_size) const {
    std::string s = get_text(id);
    if (buffer_size <= 0) return {};
    if (static_cast<int32_t>(s.size()) > buffer_size - 1) s.resize(static_cast<size_t>(buffer_size - 1));
    return s;
}

void Dialog::set_int(uint16_t id, uint32_t value, bool is_signed) {
    set_text(id, is_signed ? std::to_string(static_cast<int32_t>(value)) : std::to_string(value));
}

void Dialog::enable(uint16_t id, bool on) {
    if (Control* c = item(id)) c->enabled = on;
}

void Dialog::show(uint16_t id, bool on) {
    if (Control* c = item(id)) c->visible = on;
}

void Dialog::set_check(uint16_t id, int32_t state) {
    if (Control* c = item(id)) c->check = state;
}

int32_t Dialog::get_check(uint16_t id) const {
    const Control* c = item(id);
    return c ? c->check : 0;
}

void Dialog::limit_text(uint16_t id, uint32_t limit) {
    if (Control* c = item(id)) c->text_limit = limit;
}

int32_t Dialog::add_string(uint16_t id, const std::string& s) {
    Control* c = item(id);
    if (!c) return kCbErr;
    size_t at = c->items.size();
    if (c->sorted()) {
        at = 0;
        while (at < c->items.size() && compare_list_strings(c->items[at], s) <= 0) ++at;
    }
    return insert_string(id, static_cast<int32_t>(at), s);
}

int32_t Dialog::insert_string(uint16_t id, int32_t index, const std::string& s) {
    Control* c = item(id);
    if (!c) return kCbErr;
    if (index < 0 || index > static_cast<int32_t>(c->items.size())) index = static_cast<int32_t>(c->items.size());
    c->items.insert(c->items.begin() + index, s);
    c->item_data.insert(c->item_data.begin() + index, 0);
    if (c->cur_sel >= index) ++c->cur_sel;
    return index;
}

int32_t Dialog::delete_string(uint16_t id, int32_t index) {
    Control* c = item(id);
    if (!c || index < 0 || index >= static_cast<int32_t>(c->items.size())) return kCbErr;
    c->items.erase(c->items.begin() + index);
    c->item_data.erase(c->item_data.begin() + index);
    if (c->cur_sel == index) c->cur_sel = kCbErr;
    else if (c->cur_sel > index) --c->cur_sel;
    return static_cast<int32_t>(c->items.size());
}

void Dialog::reset_content(uint16_t id) {
    if (Control* c = item(id)) {
        c->items.clear();
        c->item_data.clear();
        c->cur_sel = kCbErr;
        c->top_index = 0;
    }
}

int32_t Dialog::count(uint16_t id) const {
    const Control* c = item(id);
    return c ? static_cast<int32_t>(c->items.size()) : kCbErr;
}

int32_t Dialog::cur_sel(uint16_t id) const {
    const Control* c = item(id);
    return c ? c->cur_sel : kCbErr;
}

int32_t Dialog::set_cur_sel(uint16_t id, int32_t index) {
    Control* c = item(id);
    if (!c) return kCbErr;
    if (index < 0 || index >= static_cast<int32_t>(c->items.size())) {
        c->cur_sel = kCbErr;
        return kCbErr;
    }
    c->cur_sel = index;
    return index;
}

std::string Dialog::item_text(uint16_t id, int32_t index) const {
    const Control* c = item(id);
    if (!c || index < 0 || index >= static_cast<int32_t>(c->items.size())) return {};
    return c->items[static_cast<size_t>(index)];
}

uint32_t Dialog::item_data(uint16_t id, int32_t index) const {
    const Control* c = item(id);
    if (!c || index < 0 || index >= static_cast<int32_t>(c->items.size())) return static_cast<uint32_t>(kCbErr);
    return c->item_data[static_cast<size_t>(index)];
}

int32_t Dialog::set_item_data(uint16_t id, int32_t index, uint32_t data) {
    Control* c = item(id);
    if (!c || index < 0 || index >= static_cast<int32_t>(c->items.size())) return kCbErr;
    c->item_data[static_cast<size_t>(index)] = data;
    return 0;
}

int32_t Dialog::find_string_exact(uint16_t id, int32_t start, const std::string& s) const {
    const Control* c = item(id);
    if (!c || c->items.empty()) return kCbErr;
    int32_t n = static_cast<int32_t>(c->items.size());
    int32_t first = (start < 0 || start >= n) ? 0 : start + 1;
    for (int32_t k = 0; k < n; ++k) {
        int32_t i = (first + k) % n;
        if (compare_list_strings(c->items[static_cast<size_t>(i)], s) == 0) return i;
    }
    return kCbErr;
}

void Dialog::end(int32_t result) { result_ = result; }

void Dialog::set_timer(uint32_t timer_id, uint32_t interval_ms) {
    for (auto& t : timers_) {
        if (t.id == timer_id) { t.interval = interval_ms; t.next = last_now_ + interval_ms; t.armed = true; return; }
    }
    timers_.push_back({timer_id, interval_ms, last_now_ + interval_ms, true});
}

void Dialog::kill_timer(uint32_t timer_id) {
    for (auto& t : timers_) if (t.id == timer_id) t.armed = false;
}

void Dialog::run_timers(uint32_t now_ms) {
    last_now_ = now_ms;
    for (size_t i = 0; i < timers_.size() && !ended(); ++i) {
        if (!timers_[i].armed || static_cast<int32_t>(now_ms - timers_[i].next) < 0) continue;
        timers_[i].next = now_ms + timers_[i].interval;
        proc_.timer(*this, timers_[i].id);
    }
}

void Dialog::click_button(uint16_t id) {
    Control* c = item(id);
    if (!c || !c->enabled || c->tmpl.cls != ControlClass::Button) return;
    uint32_t kind = c->base_style();
    if (kind == 3) {            // BS_AUTOCHECKBOX
        c->check = c->check ? 0 : 1;
    } else if (kind == 6) {     // BS_AUTO3STATE
        c->check = (c->check + 1) % 3;
    } else if (kind == 9) {     // BS_AUTORADIOBUTTON: uncheck the rest of the group
        size_t me = static_cast<size_t>(c - controls_.data());
        size_t first = me;
        while (first > 0 && !(controls_[first].tmpl.style & kWsGroup)) --first;
        for (size_t i = first; i < controls_.size(); ++i) {
            if (i != first && (controls_[i].tmpl.style & kWsGroup)) break;
            if (controls_[i].tmpl.cls == ControlClass::Button && controls_[i].base_style() == 9) controls_[i].check = 0;
        }
        c->check = 1;
    }
    focus = id;
    proc_.command(*this, id, kBnClicked);
}

void Dialog::choose_item(uint16_t id, int32_t index) {
    Control* c = item(id);
    if (!c || !c->enabled || index < 0 || index >= static_cast<int32_t>(c->items.size())) return;
    focus = id;
    if (c->tmpl.cls == ControlClass::ComboBox) {
        proc_.command(*this, id, kCbnDropDown);
        bool changed = c->cur_sel != index;
        c->cur_sel = index;
        if (changed) proc_.command(*this, id, kCbnSelChange);
        proc_.command(*this, id, kCbnCloseUp);
        proc_.command(*this, id, kCbnSelEndOk);
    } else if (c->tmpl.cls == ControlClass::ListBox) {
        c->cur_sel = index;
        if (c->tmpl.style & 1) proc_.command(*this, id, kLbnSelChange);  // LBS_NOTIFY
    }
}

void Dialog::double_click_item(uint16_t id, int32_t index) {
    choose_item(id, index);
    Control* c = item(id);
    if (c && c->tmpl.cls == ControlClass::ListBox && (c->tmpl.style & 1)) proc_.command(*this, id, kLbnDblClk);
}

void Dialog::type_text(uint16_t id, const std::string& s) {
    Control* c = item(id);
    if (!c || !c->enabled || c->tmpl.cls != ControlClass::Edit) return;
    std::string v = s;
    uint32_t limit = c->text_limit ? c->text_limit : 30000;  // edit control default
    if (v.size() > limit) v.resize(limit);
    if (v == c->text) return;
    c->text = v;
    c->modified = true;
    proc_.command(*this, id, kEnChange);
}

void Dialog::press_enter() {
    // The default push button (BS_DEFPUSHBUTTON), else IDOK.
    for (const auto& c : controls_) {
        if (c.tmpl.cls == ControlClass::Button && c.base_style() == 1 && c.visible) {
            if (c.enabled) click_button(c.tmpl.id);
            return;
        }
    }
    if (const Control* ok = item(kIdOk); ok && ok->enabled) click_button(kIdOk);
    else if (!item(kIdOk)) proc_.command(*this, kIdOk, kBnClicked);
}

void Dialog::press_escape() {
    if (const Control* c = item(kIdCancel); c && !c->enabled) return;
    proc_.command(*this, kIdCancel, kBnClicked);
}

}  // namespace ww2::ui
