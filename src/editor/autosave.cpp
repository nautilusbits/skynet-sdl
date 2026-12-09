#include "editor/autosave.h"

#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <vector>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "retroeng/editor/undo_stack.h"
#include "assets/missions/mission_file.h"
#include "editor/editor_options.h"
#include "editor/editor_prefs.h"
#include "editor/editor_session.h"
#include "editor/level_terrain.h"
#include "editor/save_slot.h"
#include "storage/user_folder.h"

namespace skynet::editor {

namespace {

namespace fs = std::filesystem;

constexpr const char* restore_popup = "Restore autosave?###autosave";
/// The delete button's reds (still, hovered, held): it takes copies away for
/// good.
const ImVec4 danger_colour(0.62f, 0.16f, 0.16f, 1.0f);
const ImVec4 danger_hovered(0.78f, 0.22f, 0.22f, 1.0f);
const ImVec4 danger_held(0.50f, 0.10f, 0.10f, 1.0f);
constexpr const char* cache_name = "cache";

}  // namespace

Autosave::Autosave(EditorSession& session, SaveSlot& save_slot,
                   LevelTerrain& terrain, const EditorPrefs& prefs)
    : session_(session),
      save_slot_(save_slot),
      terrain_(terrain),
      prefs_(prefs) {}

std::optional<std::string> Autosave::root_of(
    const EditorOptions& options,
    const std::optional<std::string>& prefs_path) {
    if (options.prefs) {
        return (fs::u8path(*options.prefs).parent_path() / cache_name /
                folder_name)
            .u8string();
    }
    if (options.offscreen || !prefs_path) {
        return std::nullopt;
    }
    return (fs::u8path(storage::cache_folder()) / folder_name).u8string();
}

void Autosave::start(const std::optional<std::string>& root) {
    if (root) {
        store_.emplace(*root);
    }
    run_stamp_ = AutosaveStore::stamp_of(std::chrono::system_clock::now());
}

std::string Autosave::doc() const {
    const OpenTarget open = session_.current();
    char key[16];
    std::snprintf(key, sizeof(key), "%s%02d", open.arena ? "a" : "m",
                  open.number);
    return AutosaveStore::doc_name(
        save_slot_.name().value_or(""), save_slot_.folder().value_or(""),
        missions::MissionFile::game_name(open.game) + "-" + key);
}

void Autosave::frame() {
    if (!store_ || prefs_.autosave_minutes <= 0 || !session_.is_dirty()) {
        since_.reset();
        return;
    }

    // The interval runs from the first unsaved edit, then from each copy.
    const Clock::time_point now = Clock::now();
    if (!since_) {
        since_ = now;
        return;
    }
    if (now - *since_ < std::chrono::minutes(prefs_.autosave_minutes)) {
        return;
    }
    since_ = now;
    write();
}

void Autosave::write() {
    EditDocument& document = *session_.doc();
    const auto fill = [&](const std::string& folder) {
        document.write_copy(folder);
        terrain_.write_copies(folder);
    };

    std::string error;
    written_doc_ = doc();
    const std::optional<std::string> written = store_->write(
        written_doc_, AutosaveStore::stamp_of(std::chrono::system_clock::now()),
        fill, error);
    if (written) {
        retroeng::Log::info("Edit", "Autosaved to " + *written);
    } else if (!error.empty()) {
        retroeng::Log::warn("Edit", "Autosave failed: " + error);
    }
}

void Autosave::opened() {
    offer_.reset();
    offer_shown_ = false;
    delete_asked_ = false;
    restored_ = false;
    written_doc_.clear();
    if (!store_ || session_.doc() == nullptr) {
        return;
    }

    offer_doc_ = doc();
    offer_ = store_->newer(offer_doc_, save_slot_.folder().value_or(""),
                           run_stamp_);
    if (offer_) {
        offer_words_ = offer_text(*offer_);
        retroeng::Log::info("Edit", "Autosave offered: " + *offer_);
    }
}

std::string Autosave::offer_text(const std::string& folder) {
    // "20261207-194501" (UTC) shown as "2026-12-07 19:45 UTC".
    const std::string stamp = fs::u8path(folder).filename().u8string();
    constexpr std::size_t stamp_minutes = 13;
    const std::string when =
        stamp.size() < stamp_minutes
            ? stamp
            : stamp.substr(0, 4) + "-" + stamp.substr(4, 2) + "-" +
                  stamp.substr(6, 2) + " " + stamp.substr(9, 2) + ":" +
                  stamp.substr(11, 2) + " UTC";
    std::string text =
        save_slot_.name()
            ? "An autosave of this mission from " + when +
                  " is newer than the last save."
            : "This mission has not been saved; an autosave from " + when +
                  " holds edits.";

    // What it brings back: "1 map, 1 terrain changed".
    try {
        const EditDocument::RestoreChanges doc =
            session_.doc()->changes_in(folder);
        const int terrains = terrain_.changes_in(folder);
        const auto count = [](int n, const char* one, const char* many) {
            return std::to_string(n) + " " + (n == 1 ? one : many);
        };
        std::string what;
        if (doc.layers > 0) {
            what = count(doc.layers, "map", "maps");
        }
        if (terrains > 0) {
            what += (what.empty() ? "" : ", ") +
                    count(terrains, "terrain", "terrains");
        }
        if (doc.mission) {
            what += what.empty() ? "the mission" : ", the mission";
        }
        text += what.empty() ? "\nIt holds nothing that differs from now."
                             : "\nIt brings back: " + what + " changed.";
    } catch (const std::exception& e) {
        text += std::string("\nIt does not read: ") + e.what();
    }
    return text;
}

void Autosave::draw() {
    draw_offer();
    draw_list();
}

void Autosave::draw_offer() {
    if (!offer_) {
        return;
    }
    if (!offer_shown_) {
        ImGui::OpenPopup(restore_popup);
        offer_shown_ = true;
    }
    if (!ImGui::BeginPopupModal(restore_popup, nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    ImGui::TextUnformatted(offer_words_.c_str());
    ImGui::TextDisabled("Restore puts its edits in as one undo step; save "
                        "to keep them.");

    // Restore or keep it for later; deleting asks once, apart and in red.
    bool close = false;
    if (ImGui::Button("Restore")) {
        restore(*offer_);
        close = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Not now")) {
        close = true;
    }

    ImGui::SameLine(0.0f, ImGui::GetFontSize() * 3.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, danger_colour);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, danger_hovered);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, danger_held);
    const char* const label = delete_asked_
                                  ? "Really delete every autosave?###delete"
                                  : "Delete autosaves...###delete";
    if (ImGui::Button(label)) {
        if (delete_asked_) {
            store_->remove(offer_doc_);
            retroeng::Log::info("Edit", "Autosaves deleted: " + offer_doc_);
            close = true;
        }
        delete_asked_ = !delete_asked_;
    }
    ImGui::PopStyleColor(3);

    if (close) {
        offer_.reset();
        delete_asked_ = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Autosave::draw_list() {
    if (!list_open_) {
        return;
    }
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 26.0f, 0.0f),
                             ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Restore Autosave", &list_open_,
                      ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }

    // The open mission's copies, newest first, each restorable.
    const std::vector<std::string> copies =
        store_ && session_.doc() != nullptr ? store_->list(doc())
                                            : std::vector<std::string>{};
    if (copies.empty()) {
        ImGui::TextDisabled("No autosaves of this mission are kept.");
    }
    for (auto copy = copies.rbegin(); copy != copies.rend(); ++copy) {
        ImGui::PushID(copy->c_str());
        if (ImGui::Button("Restore")) {
            restore(*copy);
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(
            fs::u8path(*copy).filename().u8string().c_str());
        ImGui::PopID();
    }
    ImGui::End();
}

void Autosave::discard(AutosaveEnd end) {
    since_.reset();
    offer_.reset();
    if (!store_) {
        return;
    }

    // This run's copies, under the name now, the one they went under and the
    // one the document opened with (Save As renames it). A restored copy is
    // spent once its edits are saved: then every copy of the document goes.
    const bool all = end == AutosaveEnd::Saved && restored_;
    for (const std::string& name : {doc(), written_doc_, offer_doc_}) {
        const std::size_t before = name.empty() ? 0 : store_->list(name).size();
        if (before == 0) {
            continue;
        }
        if (all) {
            store_->remove(name);
        } else {
            store_->remove_since(name, run_stamp_);
        }
        const std::size_t gone = before - store_->list(name).size();
        if (gone > 0) {
            retroeng::Log::info("Edit", "Autosaves deleted: " +
                                            std::to_string(gone) + " of " +
                                            name);
        }
    }
}

void Autosave::restore(const std::string& folder) {
    if (session_.doc() == nullptr) {
        return;
    }

    // The terrains first (their steps applied), then the layers and mission:
    // one undo step for all of it.
    constexpr const char* label = "Restore autosave";
    try {
        std::vector<std::unique_ptr<retroeng::editor::UndoCommand>> terrains =
            terrain_.restore(folder, label);
        const std::size_t terrain_count = terrains.size();
        const std::vector<std::string> layers =
            session_.doc()->restore(folder, std::move(terrains));
        restored_ = true;
        retroeng::Log::info("Edit", "Restored " +
                                        std::to_string(layers.size()) +
                                        " layers and " +
                                        std::to_string(terrain_count) +
                                        " terrains from " + folder);
    } catch (const std::exception& e) {
        retroeng::Log::error("Edit", "Autosave not restored: " +
                                         std::string(e.what()));
    }
}

}  // namespace skynet::editor
