#include "editor/preferences_window.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

#include <imgui.h>

#include "retroeng/editor/imgui_host.h"
#include "retroeng/render/shading.h"
#include "retroeng/render/shadow_cascades.h"
#include "core/look.h"
#include "core/options.h"
#include "editor/editor_prefs.h"
#include "editor/editor_window.h"
#include "editor/help_tips.h"
#include "editor/mission_opener.h"
#include "editor/panel_widgets.h"
#include "editor/prefs_file.h"
#include "editor/shown_level.h"
#include "editor/view_choices.h"
#include "settings/menu_settings.h"
#include "ui/menu/enhanced_options.h"

namespace skynet::editor {

namespace {

std::string trim(std::string text) {
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return "";
    }
    const std::size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

/// A combo of every value `step` walks through from `value` (in order), named
/// by `name`; the one picked goes back into `value`. True when it changed.
template <typename T, typename Step, typename Name>
bool choice(const char* label, T& value, Step step, Name name) {
    std::vector<T> all{value};
    for (T v = step(value, 1); v != value; v = step(v, 1)) {
        all.push_back(v);
    }
    std::sort(all.begin(), all.end());
    int index = static_cast<int>(std::find(all.begin(), all.end(), value) -
                                 all.begin());
    std::string items;
    for (const T& v : all) {
        items += name(v);
        items.push_back('\0');
    }
    const bool picked = ImGui::Combo(label, &index, items.c_str());
    help_tips::item(HelpPanel::Preferences, label);
    if (!picked || index < 0 ||
        all[static_cast<std::size_t>(index)] == value) {
        return false;
    }
    value = all[static_cast<std::size_t>(index)];
    return true;
}

/// The ENHANCED OPTIONS rows on `p`, with the game screen's steps and names;
/// true when one changed.
bool enhanced_settings(EditorPrefs& p) {
    using menu::EnhancedOptions;
    using settings::MenuSettings;

    bool changed = false;
    changed |= choice(
        "Shadows", p.shadows,
        [](retroeng::render::ShadowQuality q, int by) {
            return EnhancedOptions::step_shadows(q, by);
        },
        [](retroeng::render::ShadowQuality q) {
            return EnhancedOptions::name(q);
        });
    changed |= choice(
        "Anti-aliasing", p.anti_aliasing,
        [](retroeng::render::AntiAliasing a, int by) {
            return EnhancedOptions::step_anti_aliasing(a, by);
        },
        [](retroeng::render::AntiAliasing a) {
            return EnhancedOptions::name(a);
        });
    changed |= choice(
        "Lights", p.light_budget,
        [](int budget, int by) {
            return EnhancedOptions::step_light_budget(budget, by);
        },
        [](int budget) { return EnhancedOptions::lights_name(budget); });

    // Ambient in the game's steps (e.g. 100 %, 110 %).
    int ambient = p.ambient;
    const bool slid =
        ImGui::SliderInt("Ambient", &ambient, MenuSettings::min_ambient,
                         MenuSettings::max_ambient, "%d %%");
    help_tips::item(HelpPanel::Preferences, "Ambient");
    if (slid) {
        // MathF.Round: to the nearest step, halves to the even one.
        const int rounded =
            static_cast<int>(std::nearbyintf(
                static_cast<float>(ambient) /
                static_cast<float>(MenuSettings::ambient_step))) *
            MenuSettings::ambient_step;
        ambient = EnhancedOptions::step_ambient(rounded, 0);
        changed |= ambient != p.ambient;
        p.ambient = ambient;
    }

    bool occlusion = p.ambient_occlusion;
    bool glow = p.glow;
    // Both drawn before the test: || would skip the second.
    const bool occlusion_set = ImGui::Checkbox("Ambient occlusion", &occlusion);
    help_tips::item(HelpPanel::Preferences, "Ambient occlusion");
    const bool glow_set = ImGui::Checkbox("Glow", &glow);
    if (occlusion_set || glow_set) {
        p.ambient_occlusion = occlusion;
        p.glow = glow;
        changed = true;
    }

    changed |= choice(
        "Surface relief", p.relief,
        [](ReliefLevel r, int by) {
            return EnhancedOptions::step_relief(r, by);
        },
        [](ReliefLevel r) { return EnhancedOptions::name(r); });
    changed |= choice(
        "Particles", p.particles,
        [](ParticleLevel p, int by) {
            return EnhancedOptions::step_particles(p, by);
        },
        [](ParticleLevel p) { return EnhancedOptions::name(p); });
    return changed;
}

}  // namespace

PreferencesWindow::PreferencesWindow(EditorWindow& window, EditorPrefs& prefs,
                                     PrefsFile& prefs_file, ViewChoices& view,
                                     ShownLevel& shown, MissionOpener& opener)
    : window_(window),
      prefs_(prefs),
      prefs_file_(prefs_file),
      view_(view),
      shown_(shown),
      opener_(opener) {}

void PreferencesWindow::draw(
    const std::function<void(EditorPrefs&)>& mcp_rows) {
    if (!show_settings_) {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(520.0f, 560.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Preferences", &show_settings_)) {
        EditorPrefs& p = prefs_;
        float speed = p.camera_speed;
        float sensitivity = p.mouse_sensitivity;
        bool invert = p.invert_y;
        float fov = p.field_of_view;
        float scale = p.ui_scale;
        float font = p.font_size;
        int look = p.default_look == Look::Enhanced ? 1 : 0;
        char data[512];
        char mods[512];
        std::snprintf(data, sizeof(data), "%s",
                      p.data_dir.value_or("").c_str());
        std::snprintf(mods, sizeof(mods), "%s",
                      p.mods_dir.value_or("").c_str());

        bool changed =
            ImGui::SliderFloat("Camera speed", &speed, 100.0f, 10000.0f, "%.0f",
                               ImGuiSliderFlags_Logarithmic);
        changed |= ImGui::SliderFloat("Mouse sensitivity", &sensitivity, 0.1f,
                                      5.0f, "%.2f");
        changed |= ImGui::Checkbox("Invert Y", &invert);
        changed |= ImGui::SliderFloat("Field of view", &fov, 30.0f, 120.0f,
                                      "%.0f deg");
        view_distance_slider(prefs_file_);
        const bool look_picked =
            ImGui::Combo("Look", &look, "ORIGINAL\0ENHANCED\0");
        help_tips::item(HelpPanel::Preferences, "Look");
        changed |= look_picked;

        changed |= ImGui::InputText("Data folder", data, sizeof(data));
        help_tips::item(HelpPanel::Preferences, "Data folder");
        ImGui::SameLine();
        if (ImGui::Button("Browse...##data")) {
            const std::string start = trim(data);
            window_.dialogs().open_folder(
                window_.window(),
                start.empty() ? std::nullopt
                              : std::optional<std::string>(start),
                [this](std::optional<std::string> picked) {
                    if (picked) {
                        prefs_.data_dir = *picked;
                        prefs_file_.mark();
                    }
                },
                "Data folder");
        }

        changed |= ImGui::InputText("Mods folder", mods, sizeof(mods));
        ImGui::SameLine();
        if (ImGui::Button("Browse...##mods")) {
            const std::string start = trim(mods);
            window_.dialogs().open_folder(
                window_.window(),
                start.empty() ? std::nullopt
                              : std::optional<std::string>(start),
                [this](std::optional<std::string> picked) {
                    if (picked) {
                        prefs_.mods_dir = *picked;
                        prefs_file_.mark();
                    }
                },
                "Mods folder");
        }
        ImGui::TextDisabled(
            "The folders take effect at the next start; the command line "
            "overrides them.");

        bool by_hand =
            ImGui::SliderFloat("UI scale", &scale, EditorPrefs::min_ui_scale,
                               EditorPrefs::max_ui_scale, "%.2f");
        by_hand |=
            ImGui::SliderFloat("Font size", &font, 8.0f, 40.0f, "%.0f pt");
        ImGui::SameLine();
        if (ImGui::Button("Reset to system")) {
            p.reset_to_system_scale(window_.imgui()->system_scale());
            scale = p.ui_scale;
            font = p.font_size;
            prefs_file_.mark();
        }
        help_tips::item(HelpPanel::Preferences, "Reset to system");
        ImGui::TextDisabled(
            p.ui_scale_auto ? "The scale follows the display the editor is on."
                            : "The scale is set by hand.");
        if (by_hand) {
            p.ui_scale_auto = false;
        }

        if (changed || by_hand) {
            p.camera_speed = speed;
            p.mouse_sensitivity = sensitivity;
            p.invert_y = invert;
            p.field_of_view = fov;
            p.ui_scale = scale;
            p.font_size = font;
            p.default_look = look == 1 ? Look::Enhanced : Look::Original;
            if (look_picked && view_.settings.look != p.default_look) {
                // The look is one setting: the view takes it now.
                view_.settings.look = p.default_look;
                view_.surfaces = Surfaces::Textured;
                opener_.reload();
            }

            const std::string data_text = trim(data);
            p.data_dir = data_text.empty()
                             ? std::nullopt
                             : std::optional<std::string>(data_text);
            const std::string mods_text = trim(mods);
            p.mods_dir = mods_text.empty()
                             ? std::nullopt
                             : std::optional<std::string>(mods_text);
            prefs_file_.mark();
        }

        // The game's ENHANCED OPTIONS: the view takes a change at once, as the
        // game's screen does.
        ImGui::SeparatorText("ENHANCED OPTIONS");
        if (enhanced_settings(p)) {
            p.apply_to(view_.settings);
            shown_.apply_look();
            prefs_file_.mark();
        }

        if (view_.settings.look != Look::Enhanced) {
            ImGui::TextDisabled("FOR THE ENHANCED LOOK ONLY");
        }

        // Autosave: a copy of an unsaved document in the cache, never the mod.
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
        if (ImGui::SliderInt("Autosave (minutes)", &p.autosave_minutes, 0,
                             EditorPrefs::max_autosave_minutes,
                             p.autosave_minutes == 0 ? "off" : "%d")) {
            prefs_file_.mark();
        }
        help_tips::item(HelpPanel::Preferences, "Autosave");

        mcp_rows(p);

        ImGui::Separator();
        if (ImGui::Checkbox("Show splash screen", &p.show_splash)) {
            prefs_file_.mark();
        }

        const std::string saved =
            prefs_file_.path() ? "Saved to " + *prefs_file_.path()
                               : "Not saved (this run has no preferences file)";
        ImGui::TextDisabled("%s", saved.c_str());
    }
    ImGui::End();
}

}  // namespace skynet::editor
