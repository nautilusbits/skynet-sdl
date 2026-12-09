#pragma once

// What the demos and the network game ask of the app around them: the moment's
// game (a data set switch changes it), its screens and its modes. AppHost is
// one.

#include <optional>
#include <string>

#include "retroeng/render/gpu_backend.h"

namespace retroeng {
class FixedLoop;
}
namespace retroeng::commands {
class CommandRegistry;
}
namespace retroeng::render {
class Renderer;
}
namespace skynet::campaign {
class CampaignControls;
class GameSession;
}  // namespace skynet::campaign
namespace skynet::formats {
class GameData;
}
namespace skynet::hud {
class DosHud;
}
namespace skynet::menu {
class MenuSystem;
}

namespace skynet::app {

/// The modes a demo or a network game starts (app_modes.h).
enum class RunMode { campaign, deathmatch };

/// How a network game's player came into it.
enum class NetRole { host, joined };

class PlayHost {
public:
    virtual ~PlayHost() = default;

    virtual campaign::GameSession& session() const noexcept = 0;
    virtual formats::GameData& data() const noexcept = 0;
    virtual hud::DosHud& hud() const noexcept = 0;
    virtual menu::MenuSystem& menu() const noexcept = 0;
    virtual campaign::CampaignControls& controls() noexcept = 0;
    virtual retroeng::commands::CommandRegistry& commands() const noexcept = 0;
    virtual retroeng::render::Renderer& renderer() const noexcept = 0;
    /// The running loop; null before and after it.
    virtual retroeng::FixedLoop* loop() const noexcept = 0;
    /// The maps come from baked blocks (a demo keeps it).
    virtual bool has_blocks() const noexcept = 0;
    /// The frames presented so far (any thread; split mode counts on main).
    virtual int presented_frames() const noexcept = 0;
    /// A VSync mode for now, as the swapchain takes it (present_mode.h).
    virtual void use_vsync(retroeng::render::VSync mode) = 0;

    /// The mode of a started game.
    virtual void enter_mode(RunMode kind) = 0;
    /// The menu closed onto the game.
    virtual void resume_game() = 0;
    /// The title over what is left behind it.
    virtual void show_title() = 0;
    /// The network screen a game was left to, with a toast.
    virtual void show_network(NetRole role,
                              const std::optional<std::string>& toast) = 0;
    /// The game left as QUIT leaves it.
    virtual void quit_to_title() = 0;
    /// Ends the loop after this frame.
    virtual void quit() noexcept = 0;
    /// A recording and a playback end, `why` in the log.
    virtual void stop_demos(const std::string& why) = 0;
    /// Waits for the frames in flight, then the avatar drawer goes: the next
    /// to go is the game whose models it draws.
    virtual void free_avatars() = 0;
};

}  // namespace skynet::app
