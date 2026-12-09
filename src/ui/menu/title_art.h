#pragma once

// Port of SkyNet.Game/Menu/TitleArt.cs: the game's title picture
// (SKYNTRMP.IMG through SKYNTRMP.COL, the front archive's: Future Shock reads
// SkyNET's copy, as its menu does) as RGBA8 for the start-up splash and the
// editor's Help > About; read from the player's data, never shipped.

#include <optional>

#include "retroeng/platform/splash_window.h"

namespace skynet::formats {
class GameData;
}

namespace skynet::menu {

class TitleArt {
public:
    /// The start-up splash's size (the engine's SplashWindow takes the
    /// picture's).
    static constexpr int splash_width = 640;
    static constexpr int splash_height = 360;

    /// The picture's size and RGBA8 pixels (rows top-down); nullopt when the
    /// data lacks it.
    static std::optional<retroeng::platform::SplashImage> load(
        formats::GameData& data);

    /// The picture for the start-up splash: splash_width x splash_height,
    /// scaled with whole pixels to cover it and its middle kept (320 x 200
    /// doubled, 20 rows cut top and bottom); nullopt when the data lacks it.
    static std::optional<retroeng::platform::SplashImage> splash(
        formats::GameData& data);

    /// Rows below `top` (a fraction of the height) darkened towards `floor` at
    /// the bottom.
    static void shade(retroeng::platform::SplashImage& art, float top,
                      float floor);

    /// `art` scaled (nearest) to cover width x height, cropped to its middle.
    static retroeng::platform::SplashImage cover(
        const retroeng::platform::SplashImage& art, int width, int height);
};

}  // namespace skynet::menu
