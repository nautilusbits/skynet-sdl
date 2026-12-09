#pragma once

// Port of SkyNet.App/GameContext.cs: everything that belongs to one game's
// data folder: the data, the sound bank and the score, the session (soldier,
// weapons, campaign), the weapon art and view-model, the vehicles and cockpit,
// the panel, the menu art and the save slots. NEW GAME -> FUTURE SHOCK
// disposes SkyNET's and makes Future Shock's (DOS SKYNET.EXE plays Future Shock
// inside SkyNET: its menus, fonts and hi-res set still come from SkyNET's
// folder); QUIT goes back.
//
// The GPU resources made here live in their own renderer scope, released with
// the context; the map's scope is the app's and must be released first.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/render/handles.h"
#include "retroeng/render/renderer.h"
#include "gameplay/hud/hud_state.h"

namespace retroeng::audio {
class Mixer;
}

namespace retroeng::render {
class BitmapFont;
}  // namespace retroeng::render

namespace skynet::formats {
class GameData;
}

namespace skynet {
namespace audio {
class MusicPlayer;
class SoundBank;
}  // namespace audio
namespace campaign {
class GameSession;
class SaveSlots;
}  // namespace campaign
namespace hud {
class DosHud;
}
namespace menu {
class MenuPainter;
}
namespace mods {
class KeptSurfaces;
}
namespace actors {
class CockpitRenderer;
}
namespace vehicles {
class VehicleRig;
}
namespace weapons {
class ViewModel;
class WeaponRenderer;
}
}  // namespace skynet

namespace skynet::app {

class GameContext {
public:
    /// The context of `data`'s game. `mixer` null: no sound (--no-sound).
    static std::unique_ptr<GameContext> create(
        formats::GameData& data, retroeng::render::Renderer& renderer,
        retroeng::audio::Mixer* mixer, HudArtSet art);

    ~GameContext();
    GameContext(const GameContext&) = delete;
    GameContext& operator=(const GameContext&) = delete;

    formats::GameData& data() const noexcept { return data_; }
    audio::SoundBank* sounds() const noexcept { return sounds_.get(); }
    audio::MusicPlayer* music() const noexcept { return music_.get(); }
    campaign::GameSession& session() const noexcept { return *session_; }

    retroeng::render::TextureHandle palette() const noexcept;
    /// The mods' surfaces kept across maps (one per game context, as the C#
    /// GameContext.Kept).
    mods::KeptSurfaces& kept() const noexcept;
    weapons::WeaponRenderer& weapon_view() const noexcept;
    weapons::ViewModel& view_model() const noexcept;
    vehicles::VehicleRig& vehicles() const noexcept;
    actors::CockpitRenderer& cockpit_view() const noexcept;
    hud::DosHud& hud() const noexcept;
    /// FONT0000.FNT, else the panel's own font.
    retroeng::render::BitmapFont* banner_font() const noexcept;
    menu::MenuPainter& menu_painter() const noexcept;
    campaign::SaveSlots& slots() const noexcept;
    /// The LOAD/SAVE bars' names of slots(), read when the context was made.
    const std::vector<std::optional<std::string>>& slot_names() const noexcept;

private:
    struct Parts;

    GameContext(formats::GameData& data, retroeng::render::Renderer& renderer,
                retroeng::audio::Mixer* mixer, HudArtSet art);

    formats::GameData& data_;
    retroeng::render::Renderer& renderer_;
    retroeng::render::Renderer::Scope scope_;
    std::unique_ptr<audio::SoundBank> sounds_;
    std::unique_ptr<audio::MusicPlayer> music_;
    std::unique_ptr<campaign::GameSession> session_;
    std::unique_ptr<Parts> parts_;
};

}  // namespace skynet::app
