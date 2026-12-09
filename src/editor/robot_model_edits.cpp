#include "editor/robot_model_edits.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/gltf.h"
#include "retroeng/core/vfs_path.h"
#include "retroeng/editor/undo_stack.h"
#include "editor/gltf_pack.h"
#include "editor/model_replace.h"

namespace skynet::editor {
namespace {

namespace vfs_path = retroeng::vfs_path;

bool file_exists(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::exists(path, error);
}

}  // namespace

// One staged change: the robot's file before and after.
class RobotModelEdits::Stage final : public retroeng::editor::UndoCommand {
public:
    Stage(std::string label, RobotModelEdits& edits, std::string name,
          std::optional<Bytes> before, std::optional<Bytes> after)
        : label_(std::move(label)),
          edits_(edits),
          name_(std::move(name)),
          before_(std::move(before)),
          after_(std::move(after)) {}

    std::string label() const override { return label_; }

    void do_it() override { edits_.set(name_, after_); }

    void undo() override { edits_.set(name_, before_); }

    bool try_merge(const retroeng::editor::UndoCommand&) override {
        return false;
    }

private:
    std::string label_;
    RobotModelEdits& edits_;
    std::string name_;
    std::optional<Bytes> before_;
    std::optional<Bytes> after_;
};

RobotModelState RobotModelEdits::state_of(const std::string& model) const {
    const std::string name = ModelReplace::name_of(model);
    const auto found = pending_.find(name);
    if (found != pending_.end()) {
        return found->second ? RobotModelState::Unsaved
                             : RobotModelState::Reverted;
    }
    return on_disk(name) ? RobotModelState::Saved : RobotModelState::None;
}

std::string RobotModelEdits::replace(retroeng::editor::UndoStack& history,
                                     const std::string& model,
                                     const std::filesystem::path& file) {
    const std::string mod = folder();
    const std::string name = ModelReplace::name_of(model);
    Bytes glb = checked(file);
    history.execute(std::make_unique<Stage>(
        "Replace robot " + name, *this, name, effective(name),
        std::optional<Bytes>(std::move(glb))));
    return name + " -> " + ModelReplace::glb_path(name, ModelTarget::Robot) +
           " in " + std::filesystem::path(mod).filename().string() +
           " (unsaved: File > Save writes it)";
}

std::string RobotModelEdits::revert(retroeng::editor::UndoStack& history,
                                    const std::string& model) {
    folder();
    const std::string name = ModelReplace::name_of(model);
    std::optional<Bytes> before = effective(name);
    if (!before) {
        return name + ": the save mod has no replacement";
    }

    history.execute(std::make_unique<Stage>(
        "Revert robot " + name, *this, name, std::move(before), std::nullopt));
    return name + ": the original (unsaved: File > Save deletes " +
           ModelReplace::glb_path(name, ModelTarget::Robot) + ")";
}

std::vector<std::string> RobotModelEdits::save() {
    const std::string mod = folder();
    std::vector<std::string> done;
    for (const auto& [name, glb] : pending_) {
        const std::string path = ModelReplace::glb_path(name, ModelTarget::Robot);
        const std::filesystem::path disk =
            std::filesystem::path(mod) / std::filesystem::path(path);
        if (!glb) {
            std::error_code error;
            std::filesystem::remove(disk, error);
            done.push_back(path);
            continue;
        }

        std::error_code error;
        std::filesystem::create_directories(disk.parent_path(), error);
        std::ofstream stream(disk, std::ios::binary | std::ios::trunc);
        if (!stream) {
            throw std::runtime_error(disk.string() + ": cannot be written");
        }
        stream.write(reinterpret_cast<const char*>(glb->data()),
                     static_cast<std::streamsize>(glb->size()));
        if (!stream) {
            throw std::runtime_error(disk.string() + ": cannot be written");
        }
        done.push_back(path);
    }

    pending_.clear();
    if (changed) {
        changed();
    }
    return done;
}

retroeng::ModOverlay RobotModelEdits::overlay(
    const std::string& save_mod) const {
    retroeng::ModOverlay edits{save_mod, {}};
    for (const auto& [name, glb] : pending_) {
        edits.files.emplace(ModelReplace::glb_path(name, ModelTarget::Robot),
                            glb);
    }
    return edits;
}

std::optional<RobotModelEdits::Bytes> RobotModelEdits::effective(
    const std::string& name) const {
    const auto found = pending_.find(name);
    return found != pending_.end() ? found->second : on_disk(name);
}

std::optional<RobotModelEdits::Bytes> RobotModelEdits::on_disk(
    const std::string& name) const {
    if (!mod_folder) {
        return std::nullopt;
    }
    const std::filesystem::path path =
        std::filesystem::path(*mod_folder) /
        std::filesystem::path(ModelReplace::glb_path(name, ModelTarget::Robot));
    if (!file_exists(path)) {
        return std::nullopt;
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return std::nullopt;
    }
    return Bytes((std::istreambuf_iterator<char>(stream)),
                 std::istreambuf_iterator<char>());
}

void RobotModelEdits::set(const std::string& name, std::optional<Bytes> glb) {
    const std::optional<Bytes> disk = on_disk(name);
    const bool same = !glb ? !disk.has_value()
                           : disk.has_value() && *disk == *glb;
    if (same) {
        pending_.erase(name);
    } else {
        pending_[name] = std::move(glb);
    }

    if (changed) {
        changed();
    }
}

std::string RobotModelEdits::folder() const {
    if (!mod_folder) {
        throw std::runtime_error(
            "No mod to write to (File > Save As picks one)");
    }
    return *mod_folder;
}

RobotModelEdits::Bytes RobotModelEdits::checked(
    const std::filesystem::path& file) {
    const std::string extension =
        vfs_path::lower_ascii(file.extension().string());
    if (extension != ".glb" && extension != ".gltf") {
        throw std::runtime_error(file.filename().string() +
                                 " is not a .glb or .gltf");
    }

    Bytes glb = GltfPack::read_file(file);
    std::optional<retroeng::AnimatedModel> model;
    try {
        model.emplace(retroeng::Gltf::load_animated(glb));
    } catch (const std::exception& error) {
        throw std::runtime_error(file.filename().string() + " does not read (" +
                                 error.what() + ")");
    }

    // Nothing to draw would make the robot invisible.
    if (model->parts().empty()) {
        throw std::runtime_error(file.filename().string() + " has no mesh");
    }
    return glb;
}

}  // namespace skynet::editor
