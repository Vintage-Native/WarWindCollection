#pragma once

#include "core/heap.hpp"
#include "core/setup.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ww1 {

// Dialog 107 uses the installed ANSI strings and the same packed records
// that mission startup consumes. Addresses refer to the caller's Memory.
struct LobbyFiles {
    virtual ~LobbyFiles() = default;
    virtual std::string directory() = 0;
    virtual void change_directory(std::string_view path) = 0;
    virtual std::optional<std::string> first(std::string_view pattern) = 0;
    virtual std::optional<std::string> next() = 0;
    virtual void close() = 0;

    // GetPrivateProfileIntA and GetPrivateProfileStringA. The latter
    // has a byte limit including the NUL. Only text up to it is written.
    virtual std::uint32_t number(std::string_view path, unsigned section, unsigned key,
                                 std::uint32_t fallback) = 0;
    virtual std::string text(std::string_view path, unsigned section, unsigned key,
                             unsigned fallback_address, unsigned destination, unsigned capacity) = 0;
};

std::string lobby_string(const Memory& memory, unsigned address, unsigned instruction);
Passage enumerate_lobby_maps(Memory& memory, Heap& heap, LobbyFiles& files);
Passage read_lobby_map(Memory& memory, LobbyFiles& files, unsigned index);

class Resources;

enum class LobbyMessage : unsigned {
    modified = 0xb8, set_modified = 0xb9, limit_text = 0xc5, check = 0xf1,
    count = 0x146, selection = 0x147, reset = 0x14b, select = 0x14e,
    item = 0x150, set_item = 0x151
};

// Child IDs are resolved by the host. Control zero denotes the dialog.
struct LobbyControls {
    virtual ~LobbyControls() = default;
    virtual unsigned send(unsigned control, LobbyMessage message, unsigned w = 0, unsigned l = 0) = 0;
    virtual unsigned add(unsigned control, std::string_view value) = 0;
    virtual void set_text(unsigned control, std::string_view value) = 0;
    virtual std::string get_text(unsigned control, unsigned capacity) = 0;
    virtual void enable(unsigned control, bool enabled) = 0;
    virtual void focus(unsigned control) = 0;
    virtual void set_timer(unsigned id, unsigned milliseconds) = 0;
    virtual void kill_timer(unsigned id) = 0;
    virtual void end(unsigned result) = 0;
    virtual void report(unsigned resource, unsigned level, std::optional<unsigned> detail = {}) = 0;
};

struct LobbyPlayer {
    unsigned id, flags;
    std::string name, role;
};

// The callback works on complete provider messages. Delivery and the
// native provider are outside the portable dialog procedures.
struct LobbyProvider {
    virtual ~LobbyProvider() = default;
    virtual std::vector<LobbyPlayer> players() = 0;
    virtual void remove(unsigned player) = 0;
    virtual void send(unsigned code, unsigned target, std::span<const std::uint8_t> payload) = 0;
    virtual std::vector<std::uint8_t> poll(unsigned timeout) = 0;
    virtual unsigned clock() = 0;
    virtual void delay(unsigned milliseconds) = 0;
    virtual void set_session(unsigned value) = 0;
    virtual void close_session() = 0;
    virtual void release() = 0;
};

// 0x485194 selected the built-in Single Player provider. The original
// send and receive routines test the provider pointer before any I/O.
class LocalLobbyProvider : public LobbyProvider {
public:
    explicit LocalLobbyProvider(const Memory& memory) : memory(memory) {}
    void send(unsigned, unsigned, std::span<const std::uint8_t>) override {
        if (memory.u32(0x4ba490, 0x4868d1)) throw Unmapped{0x4868cc};
    }
    std::vector<std::uint8_t> poll(unsigned) override {
        if (memory.u32(0x4ba490, 0x484dbb)) throw Unmapped{0x484db0};
        return {};
    }
    std::vector<LobbyPlayer> players() override { throw Unmapped{0x4863cf}; }
    void remove(unsigned) override { throw Unmapped{0x486899}; }
    void set_session(unsigned) override { throw Unmapped{0x4868c5}; }
    void close_session() override { throw Unmapped{0x4863d8}; }
    void release() override { throw Unmapped{0x4863d8}; }
private:
    const Memory& memory;
};

class Lobby;

struct WizardPage {
    unsigned id, procedure;
    std::string_view title;
};

struct SetupWindow {
    virtual ~SetupWindow() = default;
    virtual void flip_to_gdi() = 0;
    virtual std::vector<SetupProvider> providers() = 0;
    virtual unsigned bitmap(unsigned owner, std::span<const std::uint8_t> palette,
                            std::span<const std::uint8_t> dib, std::span<const std::uint8_t> pixels) = 0;
    virtual void delete_bitmap(unsigned handle) = 0;
    virtual void sheet(unsigned owner, std::string_view title, std::span<const WizardPage> pages,
                       std::span<const SetupProvider> providers, unsigned bitmap, SetupState& state) = 0;
    virtual unsigned dialog(unsigned owner, unsigned id, Lobby& callback) = 0;
    virtual void clear_cursor() = 0;
};

class Lobby {
public:
    Lobby(Memory& memory, Heap& arena, const Resources& archive, LobbyFiles& maps,
          LobbyControls& controls, LobbyProvider& provider)
        : m(memory), heap(arena), resources(archive), files(maps), ui(controls), io(provider) {}
    Passage dispatch(unsigned message, unsigned word = 0);
    Passage open(SetupWindow& window);
    Passage setup(const ExeImage& exe, SetupWindow& window);
    Passage initialize_provider(const ExeImage& exe, unsigned item, SetupState& state);
    Passage disconnect();

private:
    Memory& m;
    Heap& heap;
    const Resources& resources;
    LobbyFiles& files;
    LobbyControls& ui;
    LobbyProvider& io;

    std::string_view label(unsigned key) const;
    void caption(unsigned id);
    void initialize();
    void rebuild_maps();
    void refresh(bool selected);
    void select(unsigned control);
    void button(unsigned control);
    void update_start();
    void add_choice(unsigned control, std::string_view label, unsigned data);
    unsigned find_row(unsigned control, unsigned data);
    void race_choices();
    bool assigned(unsigned player);
    void player_choices();
    void enumerate_players();
    void display_chat(unsigned sender, std::string_view text);
    void chat();
    void timer();
    void reply();
    void cancel();
    void prepare_start();
    void start();
    void send_block(unsigned code, unsigned address, unsigned length);
    void send_map();
    void confirm(unsigned code, std::span<const std::uint8_t> data);
    void convert_slots();
    void add_provider(const SetupProvider& provider);
};

}  // namespace ww1
