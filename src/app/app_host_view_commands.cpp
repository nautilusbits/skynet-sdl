// The console (AppHost.Commands.cs): the app's own commands on the view: its
// detail, HUD, relief and renderer.

#include "app/app_host.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <unordered_map>

#include "retroeng/core/command_registry.h"
#include "retroeng/render/render_style.h"

#include "render/level.h"
#include "ui/menu/enhanced_options.h"
#include "ui/menu/view_styles.h"

namespace skynet::app {

namespace {

namespace commands = retroeng::commands;
using hud::HudStyle;
using menu::ViewStyles;
using retroeng::render::AsciiColour;
using retroeng::render::RenderStyle;
using retroeng::render::ViewMode;

}  // namespace

void AppHost::register_view_commands() {
    commands_->add(
        "detail", "detail <low|med|high>",
        [this](const commands::CommandArgs& args) {
            settings_.detail =
                args.choice(0, std::unordered_map<std::string, Detail>{
                                   {"low", Detail::Low},
                                   {"med", Detail::Medium},
                                   {"medium", Detail::Medium},
                                   {"high", Detail::High}});
            apply_settings(settings_);
            const char* names[] = {"low", "med", "high"};
            return std::string("detail ") +
                   names[static_cast<int>(settings_.detail)] + " (this run)";
        },
        "RENDER DETAIL: the far clip and the depth cue");

    commands_->add(
        "far", "far [units]",
        [this](const commands::CommandArgs& args) {
            far_override_ = args.optional_float(0, 1.0f, 1e6f);
            apply_settings(settings_);
            const float detail_far =
                Level::detail_far()[static_cast<int>(
                    settings_.detail)];
            char text[128];
            if (far_override_) {
                const float cue =
                    level_ ? level_->cue_start()
                           : std::min(Level::detail_cue_start()
                                          [static_cast<int>(settings_.detail)],
                                      *far_override_);
                std::snprintf(text, sizeof text,
                              "far %g (this run; RENDER DETAIL's is %g), cue "
                              "from %g",
                              static_cast<double>(*far_override_),
                              static_cast<double>(detail_far),
                              static_cast<double>(cue));
            } else {
                std::snprintf(text, sizeof text,
                              "far %g (RENDER DETAIL)",
                              static_cast<double>(detail_far));
            }
            return std::string(text);
        },
        "the far clip for this run, any distance (the depth cue keeps RENDER "
        "DETAIL's start); no argument: back to RENDER DETAIL's");
    register_hud_commands();
    register_style_commands();
}

void AppHost::register_hud_commands() {
    commands_->add(
        "hud", "hud <dos|hires>",
        [this](const commands::CommandArgs& args) {
            settings_.hud_art =
                args.choice(0, std::unordered_map<std::string, HudArtSet>{
                                   {"dos", HudArtSet::LowRes},
                                   {"hires", HudArtSet::HiRes}});
            apply_settings(settings_);
            return std::string("hud ") +
                   (settings_.hud_art == HudArtSet::HiRes ? "hires" : "dos") +
                   " (this run)";
        },
        "the 320 x 200 panel or the 640 x 480 set");

    commands_->add(
        "hudstyle", "hudstyle <classic|modern>",
        [this](const commands::CommandArgs& args) {
            settings_.hud_style =
                args.choice(0, std::unordered_map<std::string, HudStyle>{
                                   {"classic", HudStyle::Classic},
                                   {"modern", HudStyle::Modern}});
            apply_settings(settings_);
            return std::string("hudstyle ") +
                   (settings_.hud_style == HudStyle::Modern ? "modern"
                                                            : "classic") +
                   " (this run)";
        },
        "DOS's panel or the corner widgets over a full-frame view");
}

void AppHost::register_style_commands() {
    commands_->add(
        "relief", "relief [off|low|medium|high]",
        [this](const commands::CommandArgs& args) {
            settings_.relief =
                !args.optional_word(0)
                    ? menu::EnhancedOptions::step_relief(
                          settings_.relief, 1)
                    : args.choice(0,
                                  std::unordered_map<std::string, ReliefLevel>{
                                      {"off", ReliefLevel::Off},
                                      {"low", ReliefLevel::Low},
                                      {"medium", ReliefLevel::Medium},
                                      {"high", ReliefLevel::High}});
            apply_settings(settings_);
            const char* names[] = {"off", "low", "medium", "high"};
            return std::string("relief ") +
                   names[static_cast<int>(settings_.relief)] + " (this run)";
        },
        "ENHANCED OPTIONS' SURFACE RELIEF: how strongly the hi-res textures' "
        "normal and roughness maps light them (no argument: the next level)");

    commands_->add(
        "renderer",
        "renderer [default|ascii|engraving] [source|green|amber] | renderer "
        "view [normal|wireframe|unlit]",
        [this](const commands::CommandArgs& args) {
            if (args.optional_word(0) == "view") {
                return view_command(args);
            }
            if (!args.optional_word(0)) {
                settings_.style = ViewStyles::step(settings_.style, 1);
            } else if (const std::optional<RenderStyle> style =
                           ViewStyles::style_from(args.word(0))) {
                settings_.style = *style;
            } else {
                throw commands::CommandUsageException();
            }
            if (args.optional_word(1)) {
                const std::optional<AsciiColour> colour =
                    ViewStyles::colour_from(args.word(1));
                if (!colour) {
                    throw commands::CommandUsageException();
                }
                settings_.ascii_colour = *colour;
            }
            apply_settings(settings_);
            std::string name = ViewStyles::name(settings_.style);
            for (char& c : name) {
                c = static_cast<char>(std::tolower(
                    static_cast<unsigned char>(c)));
            }
            std::string colour;
            switch (settings_.ascii_colour) {
                case AsciiColour::Green:
                    colour = "green";
                    break;
                case AsciiColour::Amber:
                    colour = "amber";
                    break;
                case AsciiColour::Source:
                    colour = "source";
                    break;
            }
            return "renderer " + name + ", ascii " + colour + " (this run)";
        },
        ViewStyles::renderer_help);
}

std::string AppHost::view_command(const commands::CommandArgs& args) {
    // A debug view on the renderer only: MenuSettings has no field for it,
    // so it is never saved. No word: the current one.
    if (args.optional_word(1)) {
        const std::optional<ViewMode> mode = ViewStyles::view_from(args.word(1));
        if (!mode) {
            throw commands::CommandUsageException();
        }
        renderer_->set_view_mode(*mode);
    }
    return "renderer view " + ViewStyles::view_word(renderer_->view_mode()) +
           " (this run, not saved)";
}

}  // namespace skynet::app
