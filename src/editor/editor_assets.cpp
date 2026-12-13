#include "editor/editor_assets.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <utility>

#include <imgui.h>
#include <imgui_internal.h>

#include "retroeng/core/command_args.h"
#include "retroeng/core/command_registry.h"
#include "retroeng/core/log.h"
#include "retroeng/core/math.h"
#include "retroeng/editor/asset_browser.h"
#include "retroeng/editor/asset_commands.h"
#include "retroeng/editor/assets_panel.h"
#include "retroeng/editor/undo_stack.h"
#include "assets/texture_store.h"
#include "editor/assets_host.h"
#include "editor/editor_asset_host.h"
#include "editor/editor_layout.h"
#include "editor/editor_options.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/editor_tables.h"
#include "editor/editor_viewers.h"
#include "editor/editor_window.h"
#include "editor/gltf_export.h"
#include "editor/mod_mounts.h"
#include "editor/model_viewer.h"
#include "editor/play_key.h"
#include "editor/prefs_file.h"
#include "editor/robot_table_source.h"
#include "editor/save_slot.h"
#include "editor/shown_level.h"
#include "editor/table_grid.h"
#include "editor/tables_window.h"
#include "formats/game_data.h"
#include "render/level.h"

namespace skynet::editor {

namespace {

// The Model Viewer window's first place: under the Assets panel, over the 3D
// view, above the Log (the C# constants).
constexpr float model_view_width = 520.0f;
constexpr float model_view_height = 360.0f;
constexpr float model_view_min_height = 200.0f;

// The C# kinds whose selection opens the Model Viewer at once.
constexpr const char* models_kind = "Models";
constexpr const char* robots_kind = "Robots";

}  // namespace

EditorAssets::EditorAssets(const EditorOptions& options, EditorSession& session,
                           ShownLevel& shown, EditorWindow& window,
                           EditorLayout& layout, EditorPrefs& prefs,
                           PrefsFile& prefs_file, SaveSlot& save_slot,
                           ModMounts& mods, EditorViewers& viewers,
                           EditorTables& tables,
                           retroeng::commands::CommandRegistry& commands)
    : options_(options),
      session_(session),
      shown_(shown),
      window_(window),
      layout_(layout),
      prefs_(prefs),
      prefs_file_(prefs_file),
      save_slot_(save_slot),
      mods_(mods),
      viewers_(viewers),
      tables_(tables),
      commands_(commands) {}

EditorAssets::~EditorAssets() = default;

void EditorAssets::frame(const retroeng::Vec2& at, const retroeng::Vec2& size,
                         float log_top) {
    // --command runs on the first frame, whether or not the panel is shown.
    if (!command_ran_ && options_.command) {
        command_ran_ = true;
        run_command(*options_.command);
    }

    if (!prefs_.show_assets && !assets_shown_) {
        return;
    }
    if (session_.data() == nullptr) {
        return;
    }

    AssetsHost* host = for_data(*session_.data());
    if (host == nullptr || assets_panel_ == nullptr) {
        return;
    }

    host->begin_frame();
    scope_to_level(assets_panel_->browser());

    const std::optional<std::string> folder = save_slot_.folder();
    assets_panel_->commands().mod_folder = folder;
    std::optional<std::string> mod_name;
    if (folder) {
        mod_name = save_slot_.name();
    }
    assets_panel_->commands().mod_name = std::move(mod_name);
    materials_to(folder);

    layout_.panel_at(at, size);
    open_on_select(assets_panel_->browser());
    bool open = true;
    assets_panel_->draw(open);

    // PlayKey's asset-viewer focus: the panel's focus counts for its viewer.
    bool assets_focused = false;
    if (ImGui::Begin(retroeng::editor::AssetsPanel::title)) {
        assets_focused =
            ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    }
    ImGui::End();
    PlayKey::set_assets_focused(assets_focused);

    model_viewer_frame(log_top);

    // The browser's filters into the preferences.
    const retroeng::editor::AssetBrowser& browser = assets_panel_->browser();
    if (browser.kind() != prefs_.asset_kind ||
        browser.origin() != prefs_.asset_origin ||
        browser.scope_only() != prefs_.asset_map_only ||
        browser.filter() != prefs_.asset_search) {
        prefs_.asset_kind = browser.kind();
        prefs_.asset_origin = browser.origin();
        prefs_.asset_map_only = browser.scope_only();
        prefs_.asset_search = browser.filter();
        prefs_file_.mark();
    }

    // The thumbnail size: the panel keeps none across runs.
    if (assets_panel_->thumb_size() != prefs_.asset_thumb) {
        prefs_.asset_thumb = assets_panel_->thumb_size();
        prefs_file_.mark();
    }

    if (open) {
        return;
    }

    prefs_.show_assets = false;
    assets_shown_ = false;
    prefs_file_.mark();
    if (assets_host_) {
        assets_host_->forget();
    }
}

AssetsHost* EditorAssets::for_data(formats::GameData& data) {
    if (assets_panel_ != nullptr && assets_data_ == &data) {
        if (assets_host_) {
            assets_host_->set_material_history(session_.history());
        }
        return assets_host_.get();
    }

    assets_panel_.reset();
    asset_commands_.reset();
    asset_browser_.reset();
    selected_asset_key_.clear();
    materials_folder_set_ = false;
    materials_folder_.reset();

    if (assets_host_) {
        assets_host_->forget();
    }
    assets_host_.reset();

    assets_host_ = std::make_unique<EditorAssetHost>(
        viewers_, data, *window_.renderer(), save_slot_.mods_dir());

    assets_host_->set_material_history(session_.history());
    assets_host_->set_material_changed([this] { materials_changed(); });

    // The Model Viewer and its mod commands (a data set switch releases the old
    // one).
    viewers_.model_viewer();

    asset_browser_ = std::make_unique<retroeng::editor::AssetBrowser>(
        assets_host_->sources());
    asset_commands_ =
        std::make_unique<retroeng::editor::AssetCommands>(*asset_browser_);
    asset_commands_->overridden = [this](
                                      const retroeng::editor::AssetEntry& entry,
                                      const std::vector<std::string>& written) {
        asset_overridden(entry, written);
    };
    asset_commands_->revealed = [this](const retroeng::editor::AssetEntry&) {
        assets_shown_ = true;
    };
    asset_commands_->register_commands(commands_);
    // C# MaterialEdits.Register: material.get and material.set (the viewers'
    // own commands come from the hooks below).
    assets_host_->register_commands(commands_);

    commands_.add(
        "edit.undo", "edit.undo",
        [this](const retroeng::commands::CommandArgs&) -> std::string {
            retroeng::editor::UndoStack& history = session_.history();
            const std::optional<std::string> label = history.undo_label();
            if (label && history.undo()) {
                return "Undone: " + *label;
            }
            return "Nothing to undo";
        },
        "takes back the last edit (Edit > Undo)");
    commands_.add(
        "edit.redo", "edit.redo",
        [this](const retroeng::commands::CommandArgs&) -> std::string {
            retroeng::editor::UndoStack& history = session_.history();
            const std::optional<std::string> label = history.redo_label();
            if (label && history.redo()) {
                return "Redone: " + *label;
            }
            return "Nothing to redo";
        },
        "does the last undone edit again (Edit > Redo)");
    commands_.add(
        "model.gltf", "model.gltf <name|all> [dir]",
        [&data](const retroeng::commands::CommandArgs& args) {
            return model_gltf(
                data, args.word(0),
                args.optional_word(1).value_or(GltfExport::default_dir));
        },
        "writes .3D model name (or every model) as name.glb, a robot with "
        "segments also as name.robot.glb (skinned, a clip per AIS block)");

    tables_.make(assets_host_.get());

    // C# SpritesFor and SoundsFor: the sprite viewer, the sound viewer and the
    // music player, their commands.
    viewers_.sprite_viewer();
    viewers_.sound_viewer();

    assets_panel_ =
        std::make_unique<retroeng::editor::AssetsPanel>(*asset_commands_);
    assets_data_ = &data;
    assets_scope_.reset();
    from_prefs();
    return assets_host_.get();
}

TableGrid* EditorAssets::robot_grid() {
    if (session_.data() == nullptr) {
        return nullptr;
    }
    for_data(*session_.data());
    return tables_.window() != nullptr
               ? tables_.window()->grid(RobotTableSource::table_name)
               : nullptr;
}

void EditorAssets::scope_to_level(retroeng::editor::AssetBrowser& browser) {
    std::optional<std::string> scope;
    if (shown_.level()) {
        char label[32] = {};
        std::snprintf(label, sizeof(label), "MAP.%03d",
                      shown_.level()->number());
        scope = label;
    }
    if (scope == assets_scope_) {
        return;
    }
    assets_scope_ = scope;

    std::optional<std::vector<std::string>> keys;
    if (shown_.level() && assets_host_) {
        keys = assets_host_->map_keys(shown_.level()->map());
    }
    browser.set_scope(scope, keys);
}

void EditorAssets::open_on_select(retroeng::editor::AssetBrowser& browser) {
    const std::optional<retroeng::editor::AssetEntry>& selected =
        browser.selected();
    const std::string key = selected ? selected->key() : std::string();
    if (key == selected_asset_key_) {
        return;
    }
    selected_asset_key_ = key;
    if (!selected) {
        return;
    }

    const bool viewer_kind =
        selected->kind == models_kind || selected->kind == robots_kind;
    if (viewer_kind &&
        (!browser.opened() || browser.opened()->key() != selected->key())) {
        browser.set_opened(*selected);
    }
}

void EditorAssets::model_viewer_frame(float log_top) {
    if (!viewers_.made_model_viewer()) {
        return;
    }

    const ImGuiViewport* main = ImGui::GetMainViewport();
    ImGuiWindow* assets =
        ImGui::FindWindowByName(retroeng::editor::AssetsPanel::title);
    retroeng::Vec2 at;
    float width = model_view_width;
    if (assets != nullptr) {
        at = retroeng::Vec2{assets->Pos.x - main->Pos.x,
                            assets->Pos.y - main->Pos.y + assets->Size.y};
        width = assets->Size.x * 0.5f;
    }
    const float height =
        std::clamp(log_top - at.y, model_view_min_height, model_view_height);
    at.y = std::min(at.y, log_top - height);
    viewers_.made_model_viewer()->window(
        at, retroeng::Vec2{std::min(width, model_view_width), height});
}

std::string EditorAssets::model_gltf(formats::GameData& data,
                                     const std::string& which,
                                     const std::string& dir) {
    if (GltfExport::run(data, which, dir) == 0) {
        std::error_code error;
        const std::filesystem::path full =
            std::filesystem::absolute(dir, error);
        return which + ": glTF written to " + (error ? dir : full.string());
    }
    return which + ": not exported (see the log)";
}

void EditorAssets::materials_to(const std::optional<std::string>& folder) {
    if (!assets_host_) {
        return;
    }
    if (materials_folder_set_ && materials_folder_ == folder) {
        return;
    }
    materials_folder_ = folder;
    materials_folder_set_ = true;
    assets_host_->set_material_folder(folder);
}

void EditorAssets::materials_changed() {
    mods_.mount_save_mod();
    if (shown_.level()) {
        shown_.level()->textures().apply_surfaces();
    }
}

void EditorAssets::asset_overridden(const retroeng::editor::AssetEntry&,
                                    const std::vector<std::string>&) {
    if (!save_slot_.name()) {
        return;
    }
    mods_.mount_save_mod();
    refresh();
}

void EditorAssets::from_prefs() {
    if (!assets_panel_) {
        return;
    }

    retroeng::editor::AssetBrowser& browser = assets_panel_->browser();
    if (prefs_.asset_kind) {
        const std::vector<std::string> kinds = browser.kinds();
        if (std::find(kinds.begin(), kinds.end(), *prefs_.asset_kind) !=
            kinds.end()) {
            browser.set_kind(prefs_.asset_kind);
        }
    }
    browser.set_origin(prefs_.asset_origin);
    browser.set_scope_only(prefs_.asset_map_only);
    browser.set_filter(prefs_.asset_search);
    assets_panel_->set_thumb_size(prefs_.asset_thumb);
}

void EditorAssets::run_command(const std::string& line) {
    if (session_.data() != nullptr) {
        for_data(*session_.data());
    }
    for (const std::string& output : commands_.run(line)) {
        retroeng::Log::info("Edit", output);
    }
}

AssetsHost* EditorAssets::ready() {
    return for_data(*session_.data());
}

TablesWindow* EditorAssets::tables_window() {
    ready();
    if (!tables_.window()) {
        tables_.make(assets_host_.get());
    }
    return tables_.window();
}

bool EditorAssets::visible() const {
    return prefs_.show_assets || assets_shown_;
}

void EditorAssets::set_visible(bool visible) {
    prefs_.show_assets = visible;
    assets_shown_ = false;
    prefs_file_.mark();
}

void EditorAssets::refresh() {
    if (assets_panel_) {
        assets_panel_->browser().refresh();
    }
}

void EditorAssets::open_model(const std::string& name) {
    if (!assets_panel_) {
        return;
    }
    retroeng::editor::AssetBrowser& browser = assets_panel_->browser();
    // The command's words: "asset.open models NAME" (models is the kind's
    // prefix), as ModelHost.OpenModel runs it in the C# editor.
    const std::optional<std::string> kind = browser.kind_of("models");
    if (kind && browser.select(*kind, name)) {
        if (const std::optional<retroeng::editor::AssetEntry>& selected =
                browser.selected()) {
            browser.set_opened(*selected);
        }
    }
}

}  // namespace skynet::editor
