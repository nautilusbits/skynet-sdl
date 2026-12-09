#pragma once

// Port of SkyNet.Game/Hud/EndBanner.cs: the mission's end banner as
// SKYNET.EXE v1.01 draws it (FUN_00121fe3): WELLDONE.IMG "WELL DONE,
// SOLDIER!" or FAILED.IMG "MISSION FAILED, SOLDIER!" from the HUD's archive,
// blitted once centred on the view centre (160, 80) of 320 x 200, index 0
// transparent, over the last frame. The art is drawn 1:1 on DOS's screen, so
// here it is blown up by the whole number nearest the window's lines per
// screen line (200, or 480 for the hi-res art).

#include <memory>
#include <string_view>

#include "retroeng/render/rectangle.h"
#include "gameplay/hud/hud_layout.h"
#include "gameplay/hud/hud_state.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::formats {
class GameData;
}

namespace skynet {
class HudArt;
}  // namespace skynet

namespace skynet::hud {


class EndBanner {
public:
    explicit EndBanner(retroeng::render::Renderer& renderer);
    ~EndBanner();

    EndBanner(const EndBanner&) = delete;
    EndBanner& operator=(const EndBanner&) = delete;

    /// Queues `image` on the canvas of a `width` x `height` screen; false when
    /// the data has no such image.
    bool draw(const formats::GameData& data, HudArtSet set,
              std::string_view image, int width, int height,
              HudStyle style = HudStyle::Classic);

    /// Where a `w` x `h` banner lands in screen pixels: DOS subtracts half its
    /// size (w >> 1, h >> 1) from the view centre, here in whole art pixels.
    static retroeng::render::Rect place(int w, int h, bool hires, int width,
                                        int height,
                                        HudStyle style = HudStyle::Classic);

private:
    retroeng::render::Renderer* renderer_;
    std::unique_ptr<HudArt> art_;
    const formats::GameData* data_ = nullptr;
};

}  // namespace skynet::hud
