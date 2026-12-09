// AppHost.Render.cs's BuildFrame: the build's half of a frame, everything
// drawn from its snapshot, then presented.

#include "app/app_host.h"

#include <atomic>
#include <cassert>

#include "retroeng/core/dev_console.h"
#include "retroeng/core/frame_capture.h"
#include "retroeng/core/log.h"
#include "retroeng/core/prof.h"
#include "retroeng/platform/touch_controls.h"
#include "retroeng/render/bitmap_font.h"
#include "retroeng/render/console_view.h"

#include "app/app_zones.h"
#include "app/game_context.h"
#include "app/resource_churn.h"
#include "app/touch_places.h"
#include "render/actors/cockpit_renderer.h"
#include "render/actors/enemy_renderer.h"
#include "render/enhanced/cloud_drift.h"
#include "render/enhanced/enhanced_effects.h"
#include "render/weapons/view_model.h"
#include "render/weapons/weapon_renderer.h"
#include "ui/hud/dm_hud.h"
#include "ui/hud/dos_hud.h"
#include "ui/hud/end_banner.h"
#include "ui/hud/scanner_view.h"
#include "ui/hud/touch_view.h"
#include "ui/menu/menu_painter.h"
#include "ui/menu/menu_system.h"

namespace skynet::app {

namespace {

using hud::DosHud;
using retroeng::Log;
using retroeng::Prof;
using retroeng::Vec2;
using retroeng::Vec4;
using retroeng::render::BitmapFont;
using retroeng::render::Renderer;

}  // namespace

void AppHost::build_frame(FrameSnapshot& s) {
    // A phase changed since the capture without draining this build: what
    // the frame names by reference may be gone.
    // A release build skips the scene (no stale reads) but still presents,
    // so main and the build stay in step; the error is logged once.
    if (s.epochs != world_gate_.now()) {
        static std::atomic<bool> logged{false};
        if (!logged.exchange(true)) {
            Log::error("Frame", "built under other world epochs than caught");
        }
        assert(false && "a world change skipped the frame-build drain");
        renderer_->present_no_scene(s.sky);
        return;
    }

    // The frame build's own scene state (AppHost.Render.cs's BuildFrame); it
    // runs on the frame-build thread, on the single loop on main.
    renderer_->set_canvas_output(s.stereo);
    renderer_->set_stereo_grid(s.stereo_grid);
    renderer_->set_reversed_z(s.reversed_z);
    renderer_->set_style(s.style);
    // The level's clouds drift, before its draw.
    enhanced::CloudDrift::apply(*renderer_);

    if (s.level != nullptr && s.automap_open) {
        automap_.draw(s, *s.level, *data_, session(),
                      context_->menu_painter(), *renderer_);
    } else if (s.level != nullptr) {
        draw_world(s);
    }

    // The title, the pause menu and the mission screen over the view.
    if (s.live && menu_ != nullptr) {
        const auto zone = Prof::zone(AppZones::draw_menu);
        menu_->draw(context_->menu_painter());
    }

    // The developer displays, over the view and under the console.
    {
        const auto zone = Prof::zone(AppZones::draw_overlay);
        dev_overlay_.draw(s);
    }

    // The developer console opens from the top over everything, and the
    // resource churn draws itself.
    if (s.live) {
        if (console_view_ && console_) {
            const auto zone = Prof::zone(AppZones::draw_console);
            console_view_->draw(*console_, s.console_pixel);
        }
        if (churn_) {
            churn_->draw();
        }
    }

    // The frame's point lights, kept to the most important for the eye
    // (AppHost.Render.cs's present step).
    if (!s.lights_on || s.level == nullptr) {
        renderer_->set_lights(nullptr, 0);
    } else {
        effects_->apply(*renderer_, s.lights, s.eye, s.light_reach,
                        s.light_budget);
    }
    // --capture's next frame (AppHost.Render.cs): the shot's own file wins,
    // and a shot made here is copied to the capture's name. Split mode only
    // hands the frame to main here.
    {
        const auto zone = Prof::zone(AppZones::present);
        renderer_->present(s.views, s.sky, s.shot ? s.shot : s.capture_shot);
    }
    retroeng::FrameCapture::mirror(s.shot, s.capture_shot);
    if (s.shot.has_value()) {
        Log::info("App", "Screenshot: " + *s.shot);
    }
}

void AppHost::draw_world(FrameSnapshot& s) {
    // The level's own draw: the moving parts, the water and the sprites
    // (AppHost.Render.cs's BuildMap).
    {
        const auto zone = Prof::zone(AppZones::draw_level);
        s.level->draw(s.level_frame, s.eye, s.pixel_angle);
    }

    // The live robots through the animated models.
    if (s.robots && robot_renderer_) {
        const auto zone = Prof::zone(AppZones::draw_robots);
        robot_renderer_->draw(s.robot_frame, s.animation_ms);
    }

    // The deathmatch's other players and parked vehicles over the level.
    avatars_.draw(s.bodies, s.animation_ms);

    // The vehicle seen from inside.
    if (s.cockpit) {
        const auto zone = Prof::zone(AppZones::draw_cockpit);
        context_->cockpit_view().draw(s.cockpit_mode, s.cockpit_world,
                                      s.animation_ms,
                                      s.level->enhanced());
    }

    if (!s.riding) {
        const auto zone = Prof::zone(AppZones::draw_weapon);
        draw_weapons(s);
    }

    // DOS swaps the whole VGA palette to SKYNTWTR.COL while the head is
    // under.
    if (s.underwater) {
        s.level->draw_underwater();
    }

    // The on-screen controls while fingers play (or --touch): a live
    // frame.
    if (s.live) {
        if (retroeng::platform::TouchControls* touch = window_.touch()) {
            // In window pixels, as the engine places fingers, the stick
            // and the buttons; not the frame's (smaller at a render
            // scale).
            hud::TouchView::draw(*renderer_, *touch,
                                 TouchPlaces::pixels(window_),
                                 context_->banner_font());
        }
    }

    const auto hud_zone = Prof::zone(AppZones::draw_hud);
    draw_banner(s);

    // The deathmatch's read-outs over the panel: the hit flash, the
    // machine vision's marks and palette, the score lines, the chat and
    // the board, the end of the round.
    if (s.deathmatch && dm_hud_ && !s.cinematic) {
        dm_hud_->draw(s.dm_hud, hud(), context_->banner_font(),
                      s.width, s.height, s.score_board);
    }
}

void AppHost::draw_weapons(const FrameSnapshot& s) {
    const int width = s.width;
    const int height = s.height;
    // The weapons' effects, the sprites destroyed records left (the
    // campaign's and the deathmatch's items), then the gun.
    weapons::WeaponRenderer& weapon_view =
        context_->weapon_view();
    weapon_view.draw(s.weapons, s.eye, s.animation_ms);
    weapon_view.draw_drops(s.drops, s.eye, s.animation_ms);
    if (s.deathmatch) {
        weapon_view.draw_drops(s.dm_items, s.eye, s.animation_ms);
    }

    // A clean video frame (--camera-path, --no-hud): the world alone.
    if (s.cinematic) {
        return;
    }
    // A mod's 3D gun in the enhanced look (one view: not in stereo),
    // else the DOS art.
    const bool gun_drawn =
        s.views.count() == 1 &&
        view_model().draw_model(
            s.view_model, s.view_model_pose, s.views.centre,
            s.level != nullptr && s.level->enhanced(), width, height,
            s.hud_style,
            [&weapon_view](const retroeng::Vec3& at, float size,
                           const retroeng::Vec3& eye) {
                weapon_view.draw_flash(at, size, eye);
            });
    if (!gun_drawn) {
        // The gun's foot is covered by the panel drawn next.
        view_model().draw(s.view_model, width, height, s.hud_style,
                          s.view_model_pose);
        if (s.scanner && s.scanner_at) {
            hud::ScannerView::draw(*renderer_, *s.scanner, *s.scanner_at,
                                   hud(), width, height);
        }
        const bool covered =
            s.live && ((menu_ != nullptr && menu_->is_open()) ||
                       (console_ != nullptr && console_->is_open()));
        scope_.draw(*renderer_, *data_, view_model(), s,
                    covered ? weapons::ScopeCover::Screen
                            : weapons::ScopeCover::None);
    }
    hit_flash_.draw(*renderer_, *data_, s);
    hud().draw(s.hud, s.hud_text, width, height,
               s.live ? TouchPlaces::area(window_, height)
                      : retroeng::render::RectF(),
               s.hud_style, s.px_per_mm);
}

void AppHost::draw_banner(const FrameSnapshot& s) {
    const int width = s.width;
    const int height = s.height;
    // DOS's end banner over the frozen frame, centred on the view centre;
    // the text only when the data lacks the art, and after the campaign.
    bool banner_drawn = false;
    if (s.banner.has_value()) {
        if (!end_banner_) {
            end_banner_ = std::make_unique<hud::EndBanner>(*renderer_);
        }
        banner_drawn =
            end_banner_->draw(*data_, hud().art_set(), *s.banner, width,
                              height, s.hud_style);
    }
    if (!banner_drawn && s.banner_text.has_value()) {
        BitmapFont* font = context_->banner_font();
        if (font != nullptr && height > 0) {
            const float unit = Renderer::canvas_height /
                               static_cast<float>(height);
            const float pixel =
                static_cast<float>(DosHud::pixel_scale(width, height)) *
                2.0f * unit;
            const Vec2 at{width * unit / 2.0f, height * unit * 0.3f};
            retroeng::render::text_batcher::draw_shadowed(
                *renderer_, *font, *s.banner_text, at, pixel,
                Vec4{0.42f, 0.92f, 0.48f, 1.0f},
                Vec4{0.0f, 0.0f, 0.0f, 0.8f}, 1,
                retroeng::render::TextAlign::centre);
        }
    }
}

bool AppHost::live_ui() {
    // What the frame build would read live (AppHost.Threads.cs's LiveUi): the
    // menus (their toast too), the console while any of it shows, the touch
    // controls, the resource churn's draws and the automap (the movers'
    // poses and the records seen).
    return (menu_ != nullptr &&
            (menu_->is_open() || menu_->toast().has_value())) ||
           (console_ != nullptr &&
            (console_->is_open() || console_->slide() > 0.0f)) ||
           window_.touch() != nullptr || churn_ != nullptr ||
           automap_.is_open();
}

}  // namespace skynet::app
