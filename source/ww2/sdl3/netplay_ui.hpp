#pragma once

// The multiplayer screen (handler 0x43bae0) in the SDL front end: the setup
// wizard (0x4435e0, dialogs 500..505 in a wizard property sheet), the lobby
// (dialog 607, 0x464ab0), the message boxes of 0x4486a0, and the black
// screen of the start handshake. The page and lobby procedures are the ported
// ones in core/netplay; this class supplies the windows around them.

#include "core/netplay/dialog.hpp"
#include "core/netplay/lobby_dialog.hpp"
#include "core/netplay/wizard.hpp"
#include "sdl3/dialog_view.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ww2 {

class WarWindEngine;
class UdpTransport;

class NetplayUi {
public:
    NetplayUi(WarWindEngine& engine, SDL_Window* window);
    ~NetplayUi();

    // Main-menu action 0 (0x424649) followed by the screen's enter (0x43be66).
    void enter_from_main_menu();
    // Command line (--net-host / --net-join without --net-frames): the lobby
    // opens once the transport has a player.
    void enter_lobby(std::unique_ptr<net::Transport> transport);

    bool active() const { return stage_ != Stage::Idle; }
    // Routes one SDL event; returns true when the multiplayer screen used it.
    bool handle_event(const SDL_Event& e);
    // Message-loop work: dialog timers, the EnumSessions thread, posted sheet
    // messages, and the screen's tick (0x43bbfa).
    void idle();
    // Draws the screen into the 640x480 RGBA frame.
    void render(std::vector<uint8_t>& rgba);

private:
    enum class Stage { Idle, Wizard, Joining, Lobby, Handshake };
    struct Box {
        int32_t level = 0;
        std::string text;
        std::optional<int32_t> pressed;   // button index being held
    };
    struct BoxLayout {
        DialogRect outer, client, icon;
        std::vector<std::string> lines;
        int32_t text_x = 0, text_y = 0;
        std::vector<DialogRect> buttons;
        std::vector<std::string> labels;
    };

    // Wizard sheet geometry (comctl32 wizard frame around 276 x 140 dlu pages).
    struct SheetLayout {
        DialogRect outer, client;
        int32_t page_x = 0, page_y = 0;
        int32_t line_y = 0;
        DialogRect back, next, cancel;
    };

    std::string res(uint32_t index) const;
    void message_box(int32_t level, const std::string& text);
    BoxLayout box_layout(const Box& m) const;
    void box_answer(int32_t button);
    bool handle_box_event(const SDL_Event& e);
    void draw_box(std::vector<uint8_t>& rgba, const Box& m) const;

    SheetLayout sheet_layout() const;
    bool handle_wizard_event(const SDL_Event& e);
    void draw_wizard(std::vector<uint8_t>& rgba);
    void wizard_closed();

    void open_lobby();
    void lobby_ended(int32_t result);
    DialogRect lobby_outer() const;

    void back_to_main_menu();     // 0x424f00 enter
    void shutdown_network();      // 0x4434b0
    void draw_cursor(std::vector<uint8_t>& rgba) const;

    WarWindEngine& engine_;
    SDL_Window* window_ = nullptr;
    DialogView view_;
    Stage stage_ = Stage::Idle;
    bool black_ = false;            // colour fill after the wizard
    bool cursor_hidden_ = false;    // SetCursor(NULL) after the wizard
    int32_t mouse_x_ = 0, mouse_y_ = 0;

    std::unique_ptr<UdpTransport> udp_;            // the DirectPlay object
    std::unique_ptr<net::Transport> transport_;    // what the session runs on
    std::unique_ptr<net::NetWizard> wizard_;
    std::unique_ptr<net::NetSession> session_;
    std::unique_ptr<net::LobbyDialog> lobby_proc_;
    std::unique_ptr<ui::Dialog> lobby_;
    std::optional<ui::BitmapResource> wiz_bitmap_;
    // Screen colour of each WIZ1 colour-table entry after CreateDIBitmap
    // matched it against the 236-entry logical palette (0x443ad0).
    std::array<uint32_t, 256> wiz_rgb_{};
    std::deque<Box> boxes_;

    class WizardRegistry;
    std::unique_ptr<WizardRegistry> registry_;
};

}  // namespace ww2
