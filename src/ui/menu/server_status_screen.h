#pragma once

// Port of SkyNet.Game/Menu/ServerStatusScreen.cs: SERVER STATUS, the host
// screen's START with DEDICATED Y. A dedicated server running inside the game,
// with no player of its own, drawn in the DOS panel kit (OPTIONS.IMG's stone
// and wells, as MODS and DISPLAY): the server's name and port, the arena and
// the rotation, the time left, the players, the last log lines; NEXT MAP and
// QUIT. The screen keeps the server going (tick() is the server's frame); QUIT
// stops it for everybody and goes back to the host screen, Back or Esc asks
// first (STOP THE SERVER? YES / NO, the server running on under the box). A
// PUBLIC server shows what the master server says of it.

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "retroeng/render/rectangle.h"
#include "ui/menu/screens.h"
#include "net/dm_dedicated.h"

namespace skynet::menu {

class ServerStatusScreen final : public PanelScreen {
public:
    static constexpr LayoutSize panel_size{300, 186};
    static constexpr int rows = 6;
    static constexpr int log_rows = 4;
    static constexpr retroeng::render::Rect info_rect{6, 20, 288, 24};
    static constexpr retroeng::render::Rect players_rect{
        6, 47, 288, rows * 10 + 4};
    static constexpr retroeng::render::Rect log_rect{
        6, 115, 288, log_rows * 10 + 4};
    static constexpr retroeng::render::Rect next_rect{6, 164, 90, 18};
    static constexpr retroeng::render::Rect quit_rect{
        panel_size.width - MenuLayout::options_exit.width - 6, 164,
        MenuLayout::options_exit.width + 6, 18};

    explicit ServerStatusScreen(std::unique_ptr<net::DmDedicated> server);

    std::string name() const override { return "serverstatus"; }
    void opened() override;
    void tick(float seconds) override;
    void back() override;
    void draw(MenuPainter& painter) override;

    net::DmDedicated& server() { return *server_; }
    const net::DmDedicated& server() const { return *server_; }

    /// The info box's two lines.
    std::pair<std::string, std::string> info() const;
    /// The master server's word on a PUBLIC server, for the info box.
    std::string public_tag() const;

private:
    void quit();
    static std::string fit(MenuPainter& p, std::string text, int width);

    std::unique_ptr<net::DmDedicated> server_;
    bool quit_ = false;
};

}  // namespace skynet::menu
