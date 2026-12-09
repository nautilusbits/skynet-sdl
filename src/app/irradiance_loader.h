#pragma once

// Port of SkyNet.App/AppHost.Irradiance.cs and AppHost.DataVersion.cs's
// IrradianceOf: the ENHANCED look's bounced light baked at a map's first load,
// on a worker, while the load's thread shows its progress (main keeps
// answering the window: no ANR on Android), then kept in the cache.
//
//   enter_level -> load -> cache hit ----------------------------------------> set_irradiance
//                       \ miss -> IrradianceJob -> "PREPARING LIGHTING n%" -> save -/
//                                  quit / back -> left: the even ambient
//                                  another map -> left one cancelled

#include <functional>
#include <memory>
#include <string>
#include <unordered_set>

#include "core/look.h"

namespace retroeng::render {
class IrradianceVolume;
}
namespace skynet {
class Level;
}
namespace skynet::enhanced {
class IrradianceJob;
}
namespace skynet::formats {
class GameData;
}

namespace skynet::app {

class DataPrint;
class LoadingScreen;

class IrradianceLoader {
public:
    /// Whether a bake waited for goes on: a closed window (quit) or Esc /
    /// Android's back abandons it.
    enum class Wait { go_on, abandon };
    using Volume = std::shared_ptr<const retroeng::render::IrradianceVolume>;

    /// `poll`: the window's events while a bake is waited for.
    IrradianceLoader(DataPrint& print, LoadingScreen& loading,
                     std::function<Wait()> poll);

    /// The map's baked bounced light from the cache; in the ENHANCED look a
    /// miss is baked now. Null: the even ambient.
    Volume load(const Level& map,
                const std::shared_ptr<formats::GameData>& data, Look look);

private:
    /// How a bake waited for ended.
    enum class BakeWait { done, abandoned };

    /// The map's volume baked on a worker while the loading frame shows its
    /// progress, then saved to `file`; null (logged) when the bake fails,
    /// failed before this session, or the player quits or backs out.
    Volume bake(const Level& map,
                const std::shared_ptr<formats::GameData>& data,
                const std::string& file);
    /// The job of `file`'s bake: the one left behind, or a new one.
    std::shared_ptr<enhanced::IrradianceJob> job_of(
        const Level& map, const std::shared_ptr<formats::GameData>& data,
        const std::string& file);
    /// The bake's progress shown until it is done or abandoned.
    BakeWait wait_for(const enhanced::IrradianceJob& job);
    /// The bake's loading frame ("PREPARING LIGHTING 40%"); none behind a
    /// seamless swap.
    void draw_lighting(float progress);

    DataPrint& print_;
    LoadingScreen& loading_;
    std::function<Wait()> poll_;
    /// The bakes that failed this session (their files): not tried again.
    std::unordered_set<std::string> failed_;
    bool rate_read_ = false;
    /// The bake the player backed out of (its file): one at a time, resumed at
    /// its map's next load, cancelled by another map's; destroyed with the
    /// host.
    std::shared_ptr<enhanced::IrradianceJob> left_;
    std::string left_file_;
};

}  // namespace skynet::app
