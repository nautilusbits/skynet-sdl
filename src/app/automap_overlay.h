#pragma once

// Port of SkyNet.App/AppHost.Automap.cs: the automap in the app (SKYNET.EXE
// v1.01 FUN_0013dc00, the CONTROLS AUTOMAP key): the soldier's view marks what
// it shows seen every frame; the key opens a full screen that pauses the
// campaign (none in a deathmatch, as DOS's network game has none); its own
// keys turn, tilt and zoom it; Esc, the key again or EXIT closes it.
//
//   capture_frame -- mark_seen --> session.seen <-- save / load, map change,
//                                                   clearautomap
//   game_keys_or_menu -- frame --> AutomapScreen (camera, bar)
//   build_frame -- draw --> AutomapView (art, then the 3D inset)

#include <memory>
#include <optional>

#include "ui/automap/automap_index.h"
#include "ui/automap/automap_screen.h"
#include "ui/automap/automap_view.h"

namespace retroeng {
struct Mat4;
struct Vec3;
}  // namespace retroeng
namespace retroeng::platform {
class Input;
}
namespace retroeng::render {
class Renderer;
}

namespace skynet {
class Level;
}
namespace skynet::campaign {
class CampaignControls;
class GameSession;
}  // namespace skynet::campaign
namespace skynet::formats {
class GameData;
}

namespace skynet::app {

struct FrameSnapshot;

class AutomapOverlay {
public:
    /// The level goes: its index is made again for the next, wherever that is
    /// in memory.
    void drop_level();
    /// The data set goes: its art and models too.
    void drop_data();

    /// What a frame of it did: nothing (it is shut), took the frame's input,
    /// or took it and closed.
    enum class Step { shut, open, closed };

    bool is_open() const noexcept { return screen_.is_open(); }
    /// Opens on the soldier's eye and look.
    void open(campaign::GameSession& session);
    /// A frame of the open automap: its keys and bar. A null `level` closes
    /// it.
    Step frame(const Level* level, retroeng::platform::Input& input,
               const campaign::CampaignControls& controls,
               retroeng::render::Renderer& renderer, int window_height,
               float seconds);

    /// The level's index, built once per level during the load, so the first
    /// frame does not (it reads every model of the map).
    void prepare(Level& level, const formats::GameData& data);
    /// DOS's FUN_00136fb1 after each frame: what the soldier's view holds is
    /// seen.
    void mark_seen(Level& level, const formats::GameData& data,
                   campaign::GameSession& session,
                   const retroeng::Mat4& view_projection,
                   const retroeng::Vec3& eye);
    /// The camera's numbers into the frame, so its build needs no live state.
    void capture(FrameSnapshot& s) const;
    /// The automap's frame in place of the map's: the art on the canvas, the
    /// 3D over it.
    void draw(const FrameSnapshot& s, Level& map,
              const formats::GameData& data, campaign::GameSession& session,
              menu::MenuPainter& painter,
              retroeng::render::Renderer& renderer);

private:
    automap::AutomapScreen screen_;
    std::unique_ptr<automap::AutomapView> view_;
    std::optional<automap::AutomapIndex> index_;
    /// The level the index was built for (made again for each map).
    const Level* index_level_ = nullptr;
};

}  // namespace skynet::app
