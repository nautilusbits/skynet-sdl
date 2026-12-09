#include "app/stereo_view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <utility>
#include <vector>

#include "retroeng/core/command_registry.h"
#include "retroeng/platform/head_look.h"
#include "retroeng/platform/head_pose.h"
#include "retroeng/platform/window.h"

#include "app/options.h"
#include "app/platform_hooks.h"
#include "settings/menu_settings.h"

namespace skynet::app {

namespace {

namespace commands = retroeng::commands;
using retroeng::render::LensProfile;
using retroeng::render::StereoLayout;
using retroeng::render::StereoOutput;
using retroeng::render::StereoRig;
using settings::MenuSettings;

}  // namespace

StereoView::StereoView(const Options& options,
                       settings::MenuSettings& settings,
                       const std::string& settings_path,
                       retroeng::platform::Window& window)
    : options_(options),
      settings_(settings),
      settings_path_(settings_path),
      window_(window),
      brightness_(PlatformHooks::window_brightness) {}

StereoOutput StereoView::output() {
    if (!run_read_) {
        run_ = options_.stereo;
        run_read_ = true;
    }

    StereoOutput output =
        run_.has_value()
            ? *run_
            : StereoOutput::parse(settings_.stereo).value_or(
                  StereoOutput::mono());
    if (output.layout == StereoLayout::Viewer) {
        // The viewer's lens (--viewer, else the setting's preset or custom
        // coefficients) and the screen's width that puts each eye under its
        // lens (--screen-mm, else the phone's).
        const std::optional<LensProfile> preset =
            options_.viewer.has_value()
                ? LensProfile::preset(*options_.viewer)
                : std::nullopt;
        output.lens = preset.value_or(settings_.lens());
        // G6: 3D VIEW's HUD SIZE and HEIGHT on --viewer's preset too.
        if (preset.has_value()) {
            output.lens.canvas_scale =
                static_cast<float>(settings_.hud_size) / 100.0f;
            output.lens.canvas_lift =
                static_cast<float>(settings_.hud_lift) / 100.0f;
        }
        output.screen_mm =
            options_.screen_mm.value_or(window_.width_mm());
    }
    return output;
}

StereoRig StereoView::rig() const {
    return StereoRig{
        static_cast<float>(std::clamp(
            settings_.stereo_separation, 0,
            MenuSettings::max_stereo_separation)),
        static_cast<float>(std::clamp(
            settings_.stereo_depth, MenuSettings::min_stereo_depth,
            MenuSettings::max_stereo_depth)),
        static_cast<float>(std::clamp(
            options_.canvas_depth.value_or(settings_.canvas_depth), 0,
            MenuSettings::max_canvas_depth))};
}

void StereoView::apply_frame(const StereoOutput& stereo) {
    window_.track_head(
        options_.head.value_or(settings_.head_tracking),
        options_.aim.value_or(settings_.aim));
    window_.tap_only(stereo.layout == StereoLayout::Viewer);
    brightness_.update(settings_.screen_brightness, stereo.layout);
}

void StereoView::apply(const MenuSettings& settings) {
    if (!applied_.empty() && applied_ != settings.stereo) {
        // 3D VIEW's MODE changed: --stereo ends for this run.
        run_.reset();
        run_read_ = true;
    }

    applied_ = settings.stereo;
}

void StereoView::save() const {
    // The 3D VIEW settings into the file, the way the menus' save does; an
    // offscreen run (tests, demos) leaves the player's file alone.
    if (options_.offscreen) {
        return;
    }

    MenuSettings stored = settings::SettingsStore::load(settings_path_);
    stored.stereo = settings_.stereo;
    stored.stereo_separation = settings_.stereo_separation;
    stored.stereo_depth = settings_.stereo_depth;
    stored.canvas_depth = settings_.canvas_depth;
    stored.viewer = settings_.viewer;
    stored.lens_k1 = settings_.lens_k1;
    stored.lens_k2 = settings_.lens_k2;
    // G6: HUD SIZE and HEIGHT.
    stored.hud_size = settings_.hud_size;
    stored.hud_lift = settings_.hud_lift;
    stored.head_tracking = settings_.head_tracking;
    stored.aim = settings_.aim;
    settings::SettingsStore::save(stored, settings_path_);
}

void StereoView::register_commands(commands::CommandRegistry& commands) {
    register_stereo(commands);
    register_viewer(commands);
    register_head(commands);
}

void StereoView::register_stereo(commands::CommandRegistry& commands) {
    commands::Command stereo;
    stereo.name = "stereo";
    stereo.usage =
        "stereo [off|sbs|sbsr|sbsfull|crossview|tab|tabr|int|intr|viewer] "
        "[separation] [depth] [canvas depth]";
    stereo.run = [this](const commands::CommandArgs& args) {
        if (const std::optional<std::string> name = args.optional_word(0)) {
            const std::optional<retroeng::render::StereoOutput> output =
                retroeng::render::StereoOutput::parse(*name);
            if (!output) {
                throw commands::CommandUsageException();
            }
            settings_.stereo = output->name();
            // The console's choice stands for this run, --stereo's or not.
            run_.reset();
            run_read_ = true;
            if (const std::optional<int> separation = args.optional_int(
                    1, 0, MenuSettings::max_stereo_separation)) {
                settings_.stereo_separation = *separation;
            }
            if (const std::optional<int> depth = args.optional_int(
                    2, MenuSettings::min_stereo_depth,
                    MenuSettings::max_stereo_depth)) {
                settings_.stereo_depth = *depth;
            }
            if (const std::optional<int> canvas = args.optional_int(
                    3, 0, MenuSettings::max_canvas_depth)) {
                settings_.canvas_depth = *canvas;
            }
            save();
        }
        return "stereo " + output().name() + ", separation " +
               std::to_string(settings_.stereo_separation) + ", depth " +
               std::to_string(settings_.stereo_depth) + ", canvas depth " +
               std::to_string(settings_.canvas_depth);
    };
    stereo.help =
        "the stereo output (both eyes on one screen), the eyes' distance "
        "apart, the depth shown at the screen and the HUD's depth (0: at "
        "the screen)";
    stereo.arguments = [](int index) {
        std::vector<std::string> words;
        if (index == 0) {
            for (const std::string_view name :
                 retroeng::render::StereoOutput::names()) {
                words.emplace_back(name);
            }
        }
        return words;
    };
    commands.add(std::move(stereo));
}

void StereoView::register_viewer(commands::CommandRegistry& commands) {
    commands::Command viewer;
    viewer.name = "viewer";
    viewer.usage = "viewer [generic|cardboard1|cardboard2|flat|custom] [k1 k2]";
    viewer.run = [this](const commands::CommandArgs& args) {
        if (const std::optional<std::string> word = args.optional_word(0)) {
            const std::string name = commands::ascii_lower(*word);
            const bool known = name == "generic" ||
                               name == "cardboard1" ||
                               name == "cardboard2" ||
                               name == "flat" || name == "custom";
            if (!known) {
                throw commands::CommandUsageException();
            }
            settings_.viewer = name;
            if (args.optional_word(1) && args.optional_word(2)) {
                // The custom coefficients, in hundredths (as the settings
                // keep them).
                settings_.viewer = "custom";
                settings_.lens_k1 = std::clamp(
                    static_cast<int>(
                        std::lround(args.float_value(1) * 100.0f)),
                    0, MenuSettings::max_lens_k);
                settings_.lens_k2 = std::clamp(
                    static_cast<int>(
                        std::lround(args.float_value(2) * 100.0f)),
                    0, MenuSettings::max_lens_k);
            }
            save();
        }
        const retroeng::render::LensProfile lens = settings_.lens();
        char line[160];
        std::snprintf(line, sizeof line,
                      "viewer %s: k1 %.2f, k2 %.2f (stereo viewer shows it)",
                      settings_.viewer.c_str(), static_cast<double>(lens.k1),
                      static_cast<double>(lens.k2));
        return std::string(line);
    };
    viewer.help =
        "the phone viewer's lens: a preset, or custom with its two "
        "distortion coefficients";
    viewer.arguments = [](int index) {
        std::vector<std::string> words;
        if (index == 0) {
            words = {"generic", "cardboard1", "cardboard2", "flat",
                     "custom"};
        }
        return words;
    };
    commands.add(std::move(viewer));
}

void StereoView::register_head(commands::CommandRegistry& commands) {
    commands::Command head;
    head.name = "head";
    head.usage = "head [off|gyro|scripted] [coupled|decoupled]";
    head.run = [this](const commands::CommandArgs& args) {
        if (const std::optional<std::string> word = args.optional_word(0)) {
            const std::string name = commands::ascii_lower(*word);
            if (name == "off") {
                settings_.head_tracking =
                    retroeng::platform::HeadTracking::Off;
            } else if (name == "gyro") {
                settings_.head_tracking =
                    retroeng::platform::HeadTracking::Gyro;
            } else if (name == "scripted") {
                settings_.head_tracking =
                    retroeng::platform::HeadTracking::Scripted;
            } else {
                throw commands::CommandUsageException();
            }
            if (const std::optional<std::string> aim = args.optional_word(1)) {
                const std::string coupling = commands::ascii_lower(*aim);
                if (coupling == "coupled") {
                    settings_.aim = retroeng::platform::AimCoupling::Coupled;
                } else if (coupling == "decoupled") {
                    settings_.aim =
                        retroeng::platform::AimCoupling::Decoupled;
                } else {
                    throw commands::CommandUsageException();
                }
            }
            save();
        }
        const retroeng::platform::HeadTracking tracking =
            options_.head.value_or(settings_.head_tracking);
        const retroeng::platform::AimCoupling aim =
            options_.aim.value_or(settings_.aim);
        return std::string("head ") +
               (tracking == retroeng::platform::HeadTracking::Off
                    ? "off"
                    : tracking == retroeng::platform::HeadTracking::Gyro
                          ? "gyro"
                          : "scripted") +
               ", aim " +
               (aim == retroeng::platform::AimCoupling::Coupled
                    ? "coupled"
                    : "decoupled");
    };
    head.help =
        "head tracking (the phone's gyroscope; scripted: a slow sweep) and "
        "whether it turns the aim";
    head.arguments = [](int index) {
        std::vector<std::string> words;
        if (index == 0) {
            words = {"off", "gyro", "scripted"};
        } else if (index == 1) {
            words = {"coupled", "decoupled"};
        }
        return words;
    };
    commands.add(std::move(head));
}

}  // namespace skynet::app
