#include "editor/unsaved_prompt.h"

#include <string>

#include <imgui.h>

#include "editor/mission_opener.h"
#include "editor/mission_save.h"
#include "editor/save_slot.h"

namespace skynet::editor {

namespace {

constexpr const char* unsaved_popup = "Unsaved changes";

}  // namespace

UnsavedPrompt::UnsavedPrompt(EditorSession& session, SaveSlot& save_slot,
                             MissionOpener& opener, MissionSave& save)
    : session_(session), save_slot_(save_slot), opener_(opener), save_(save) {}

void UnsavedPrompt::request_open(const OpenTarget& target) {
    if (session_.is_dirty()) {
        ask_open_ = target;
        return;
    }
    opener_.open_target(target);
}

void UnsavedPrompt::request_exit() {
    if (session_.is_dirty()) {
        ask_exit_ = true;
        return;
    }
    quit_ = true;
}

void UnsavedPrompt::draw() {
    if ((ask_exit_ || ask_open_) && !ask_shown_) {
        ImGui::OpenPopup(unsaved_popup);
        ask_shown_ = true;
    }

    if (!ImGui::BeginPopupModal(unsaved_popup, nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    std::string question = "The mission has unsaved edits.";
    if (save_slot_.name()) {
        question += " Save them to " + *save_slot_.name() + " or discard them?";
    } else {
        question += " Discard them?";
    }
    ImGui::TextUnformatted(question.c_str());

    const bool save_clicked = save_slot_.name() && ImGui::Button("Save");
    if (save_slot_.name()) {
        ImGui::SameLine();
    }

    const bool saved = save_clicked && save_.save();
    if (saved || ImGui::Button("Discard")) {
        if (!saved && discarded) {
            discarded();
        }
        if (ask_exit_) {
            quit_ = true;
        } else if (ask_open_) {
            if (session_.doc() != nullptr) {
                session_.doc()->mark_saved();
            }
            request_open(*ask_open_);
        }
        close();
    }

    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        close();
    }

    ImGui::EndPopup();
}

void UnsavedPrompt::close() {
    ask_exit_ = false;
    ask_open_.reset();
    ask_shown_ = false;
    ImGui::CloseCurrentPopup();
}

bool UnsavedPrompt::close_window() {
    if (session_.is_dirty() && !ask_exit_) {
        ask_exit_ = true;
        return false;
    }
    return true;
}

std::optional<OpenTarget> UnsavedPrompt::take_open() {
    const std::optional<OpenTarget> waiting = ask_open_;
    ask_open_.reset();
    return waiting;
}

}  // namespace skynet::editor
