#include "editor/prefs_file.h"

#include <utility>

#include <imgui.h>
#include "editor/editor_clock.h"

namespace skynet::editor {
namespace {

/// The pause after the last change before the preferences are written.
constexpr std::int64_t prefs_delay_ns = 500'000'000;

}  // namespace

PrefsFile::PrefsFile(EditorPrefs prefs, std::optional<std::string> path)
    : prefs_(std::move(prefs)), path_(std::move(path)) {}

void PrefsFile::save() {
    if (path_) {
        prefs_.save(*path_);
    }
}

void PrefsFile::save_when_due() {
    const std::int64_t now = now_ns();
    if (changed_) {
        changed_ = false;
        due_ = now + prefs_delay_ns;
    }
    if (due_ == 0 || now < due_ || ImGui::IsAnyItemActive()) {
        return;
    }
    due_ = 0;
    save();
}

}  // namespace skynet::editor
