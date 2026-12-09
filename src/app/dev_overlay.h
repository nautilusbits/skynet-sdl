#pragma once

// Port of AppHost.Render.cs's CaptureDevDisplays and DrawOverlay: the
// developer displays (F11 the FPS readout, F12 the debug overlay) and what
// they show: the frames' times, the text (made again four times a second), the
// report behind the objective pointer, the zone timer.
//
//   capture (simulation) -> FrameSnapshot's overlay fields -> draw (build)

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/core/dev_displays.h"
#include "retroeng/core/frame_stats.h"
#include "retroeng/core/overlay_text.h"
#include "retroeng/core/overlay_zones.h"
#include "retroeng/core/zone_times.h"
#include "retroeng/render/renderer.h"

#include "app/present_rate.h"
#include "ui/devtools/game_lines.h"

namespace retroeng::commands {
class CommandRegistry;
}
namespace retroeng::platform {
class Input;
class Window;
}  // namespace retroeng::platform
namespace retroeng::render {
class BitmapFont;
class OverlayView;
}  // namespace retroeng::render

namespace skynet {
class Level;
}
namespace skynet::campaign {
class GameSession;
}
namespace skynet::devtools {
class ObjectivePointer;
}
namespace skynet::settings {
struct MenuSettings;
}
namespace skynet::vehicles {
class VehicleRig;
}

namespace skynet::app {

struct FrameSnapshot;
struct Options;

/// The game as the overlay's sample reads it. No `level`: no map.
struct DevScene {
    retroeng::render::Renderer& renderer;
    retroeng::platform::Window& window;
    campaign::GameSession& session;
    const Level* level = nullptr;
    vehicles::VehicleRig& vehicles;
    std::optional<float> far_override;
};

class DevOverlay {
public:
    /// `settings` and `settings_path`: where a switched display is kept.
    DevOverlay(const Options& options, settings::MenuSettings& settings,
               const std::string& settings_path);
    ~DevOverlay();

    /// The displays as the settings, or this run's command line, have them.
    void start();
    void register_commands(retroeng::commands::CommandRegistry& registry);

    /// The HUD's text font it draws in (null: none), which the art set
    /// replaces.
    void use_font(retroeng::render::Renderer& renderer,
                  retroeng::render::BitmapFont* font);
    /// The settings' FPS readout reaches the displays; this run's command
    /// line, at the start, is not overruled.
    void apply(const settings::MenuSettings& settings);

    /// A pump saw `presented` frames presented so far: the readout counts
    /// those, not the pumps (split mode pumps apart from main's presents).
    void pumped(std::chrono::steady_clock::time_point now, int presented) {
        present_rate_.pump(now, presented);
    }
    /// F11 and F12.
    void keys(retroeng::platform::Input& input);
    /// The GPU bytes held, set on main after each present and shown by the
    /// simulation's captures.
    void set_memory(const retroeng::render::RenderMemory& memory) {
        gpu_texture_bytes_ = memory.texture_bytes;
        gpu_mesh_bytes_ = memory.mesh_bytes;
    }

    /// What the FPS readout and the debug overlay show of this frame, its
    /// lines from `top` down: the text is made again four times a second, the
    /// pointer's search once a second, because the numbers are averages.
    void capture(FrameSnapshot& s, const DevScene& scene, float top);
    /// The renderer's upload submits since the last frame caught.
    int count_uploads(const retroeng::render::Renderer& renderer);
    void draw(const FrameSnapshot& s);

private:
    /// Everything the debug overlay shows of this moment.
    retroeng::devtools::OverlaySample sample(const DevScene& scene);
    /// The zone timer runs while the debug overlay is on (AppHost.cs's
    /// ApplyZoneTimer).
    void apply_zone_timer();
    /// A display was switched: the text again, the switch kept.
    void changed(const retroeng::devtools::DevDisplays& displays);

    const Options& options_;
    settings::MenuSettings& settings_;
    const std::string& settings_path_;
    retroeng::devtools::DevDisplays displays_;
    std::unique_ptr<retroeng::render::OverlayView> view_;
    PresentRate present_rate_;
    std::unique_ptr<devtools::ObjectivePointer> pointer_;
    std::string fps_text_;
    std::vector<std::string> lines_;
    devtools::ObjectiveReport objectives_;
    bool has_fps_text_ = false;
    std::chrono::steady_clock::time_point text_made_{};
    std::chrono::steady_clock::time_point pointer_made_{};
    /// The FPS readout's setting last applied (AppHost.cs's `applied`).
    bool applied_show_fps_ = false;
    retroeng::devtools::OverlayZones zones_;
    std::vector<retroeng::ZoneTime> zone_list_;
    std::atomic<long long> gpu_texture_bytes_{0};
    std::atomic<long long> gpu_mesh_bytes_{0};
    /// The renderer's upload submits as the overlay shows them: this frame's
    /// and the last caught.
    int uploads_per_frame_ = 0;
    int uploads_at_frame_ = 0;
};

}  // namespace skynet::app
