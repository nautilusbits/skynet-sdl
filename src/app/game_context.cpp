// Port of SkyNet.App/GameContext.cs.

#include "app/game_context.h"

#include <cstdint>
#include <stdexcept>
#include <utility>

#include "retroeng/audio/mixer.h"
#include "retroeng/core/log.h"
#include "retroeng/render/renderer.h"
#include "formats/game_data.h"
#include "formats/palette.h"
#include "audio/music_player.h"
#include "audio/sound_bank.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/save_game.h"
#include "ui/hud/dos_hud.h"
#include "gameplay/hud/hud_font.h"
#include "ui/menu/menu_painter.h"
#include "assets/mods/kept_surfaces.h"
#include "render/actors/cockpit_renderer.h"
#include "gameplay/vehicles/vehicle_rig.h"
#include "gameplay/weapons/inventory.h"
#include "render/weapons/view_model.h"
#include "gameplay/weapons/weapon_data.h"
#include "render/weapons/weapon_renderer.h"
#include "gameplay/weapons/weapon_system.h"

namespace skynet::app {
namespace {

using formats::GameData;
using formats::GameKind;
using formats::Palette;
using retroeng::render::Renderer;
using retroeng::render::TextureHandle;

const char* game_name(GameKind kind) {
    return kind == GameKind::SkyNet ? "SkyNet" : "Terminator: Future Shock";
}

// The game palette (SKYNET.COL) as a texture, for what is drawn across maps
// (the weapon art).
TextureHandle make_palette(Renderer& renderer, const GameData& data) {
    const std::optional<Palette> palette = data.load_palette();
    if (!palette) {
        throw std::runtime_error(
            "No game palette (SKYNET.COL) in the data folder.");
    }
    std::vector<std::uint8_t> rgba(Palette::colors * 4);
    for (int i = 0; i < Palette::colors; ++i) {
        const std::size_t at = static_cast<std::size_t>(i) * 4;
        rgba[at] = palette->r(i);
        rgba[at + 1] = palette->g(i);
        rgba[at + 2] = palette->b(i);
        rgba[at + 3] = 255;
    }
    return renderer.create_palette(rgba.data(), rgba.size());
}

}  // namespace

// Everything the context owns past the session: made in one place, destroyed
// together before the renderer scope is released.
struct GameContext::Parts {
    Parts(GameData& data, Renderer& renderer,
          campaign::GameSession& session, HudArtSet art)
        : palette(make_palette(renderer, data)),
          kept(&renderer, palette),
          weapon_view(renderer, data, palette, &kept),
          view_model(renderer, data, session.weapons().table(), art),
          vehicles(session),
          cockpit_view(renderer, data, palette, &kept),
          hud(renderer, data, art),
          banner_font(hud::load_font(data, "FONT0000.FNT")),
          menu_painter(renderer, data),
          slots(campaign::SaveSlots::default_folder(data.game())) {
        weapons::WeaponSystem& weapons = session.weapons();
        weapons.effect_frames = [this](int bank) {
            return weapon_view.frames_of(bank);
        };
        renderer.warm_up(weapon_view.preload(weapons.table()));
        // The gun in the soldier's hands, drawn under the panel.
        view_model.set_palette(palette);
        view_model.set_kept(&kept);
        view_model.attach(weapons);
        renderer.warm_up(cockpit_view.materials());
        // The panel's own sounds (AppHost's Adopt wires these to the bank).
        audio::SoundBank* sounds = session.sounds();
        hud.sound_requested = [sounds](int id) {
            if (sounds != nullptr) {
                sounds->play_2d(id);
            }
        };
        slot_names.reserve(static_cast<std::size_t>(
            campaign::SaveSlots::count));
        for (int slot = 0; slot < campaign::SaveSlots::count; ++slot) {
            slot_names.push_back(slots.label(slot));
        }
    }

    TextureHandle palette;
    /// The mods' surfaces kept across maps: made before the drawers that build
    /// their meshes (a spare index texture outlives the map it was made in).
    mods::KeptSurfaces kept;
    weapons::WeaponRenderer weapon_view;
    weapons::ViewModel view_model;
    /// The jeep and the HK: the mission table's mode on every map, the cockpit
    /// drawn from the seat.
    vehicles::VehicleRig vehicles;
    actors::CockpitRenderer cockpit_view;
    /// The DOS panel, compass, crosshair and message box on the canvas.
    hud::DosHud hud;
    std::optional<retroeng::render::BitmapFont> banner_font;
    menu::MenuPainter menu_painter;
    campaign::SaveSlots slots;
    std::vector<std::optional<std::string>> slot_names;
};

GameContext::GameContext(GameData& data, Renderer& renderer,
                         retroeng::audio::Mixer* mixer, HudArtSet art)
    : data_(data),
      renderer_(renderer),
      scope_(renderer.mark()),
      sounds_(mixer != nullptr ? audio::SoundBank::open(*mixer, data)
                               : nullptr),
      music_(mixer != nullptr
                 ? std::make_unique<audio::MusicPlayer>(*mixer, data)
                 : nullptr),
      session_(std::make_unique<campaign::GameSession>(data,
                                                             sounds_.get())) {
    // A failed mission waits for RESTART MISSION? instead of restarting by
    // itself.
    session_->auto_restart = false;
    session_->logger = [](const std::string& line) {
        retroeng::Log::info("Session", line);
    };
    parts_ = std::make_unique<Parts>(data, renderer, *session_, art);
}

std::unique_ptr<GameContext> GameContext::create(
    GameData& data, Renderer& renderer, retroeng::audio::Mixer* mixer,
    HudArtSet art) {
    std::unique_ptr<GameContext> context(
        new GameContext(data, renderer, mixer, art));
    const weapons::WeaponSystem& weapons = context->session().weapons();
    const auto& names = weapons::WeaponTable::names();
    const auto name_of = [&names](int record) -> std::string {
        return record >= 0 &&
                       record < static_cast<int>(names.size())
                   ? names[static_cast<std::size_t>(record)]
                   : "?";
    };
    std::string start;
    for (const int record : weapons.table().start_list) {
        if (!start.empty()) {
            start += ',';
        }
        start += std::to_string(record);
    }
    retroeng::Log::info(
        "Weapons", std::string(game_name(data.game())) + ": table " +
                       weapons.table().source + "; start list " + start +
                       "; in hand " +
                       name_of(weapons.inventory().primary()) + ", thrown " +
                       name_of(weapons.inventory().thrown()));
    return context;
}

GameContext::~GameContext() {
    if (music_) {
        music_->stop();
    }
    // The context's GPU resources go before the scope that holds them.
    parts_.reset();
    renderer_.release(scope_);
}

TextureHandle GameContext::palette() const noexcept { return parts_->palette; }

mods::KeptSurfaces& GameContext::kept() const noexcept {
    return parts_->kept;
}

weapons::WeaponRenderer& GameContext::weapon_view() const noexcept {
    return parts_->weapon_view;
}

weapons::ViewModel& GameContext::view_model() const noexcept {
    return parts_->view_model;
}

vehicles::VehicleRig& GameContext::vehicles() const noexcept {
    return parts_->vehicles;
}

actors::CockpitRenderer& GameContext::cockpit_view() const noexcept {
    return parts_->cockpit_view;
}

hud::DosHud& GameContext::hud() const noexcept { return parts_->hud; }

retroeng::render::BitmapFont* GameContext::banner_font() const noexcept {
    if (parts_->banner_font) {
        return &*parts_->banner_font;
    }
    return parts_->hud.text_font();
}

menu::MenuPainter& GameContext::menu_painter() const noexcept {
    return parts_->menu_painter;
}

campaign::SaveSlots& GameContext::slots() const noexcept {
    return parts_->slots;
}

const std::vector<std::optional<std::string>>& GameContext::slot_names()
    const noexcept {
    return parts_->slot_names;
}

}  // namespace skynet::app
