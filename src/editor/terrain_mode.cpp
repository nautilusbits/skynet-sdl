#include "editor/terrain_mode.h"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>

namespace skynet::editor {

namespace {

std::string file_name(const std::string& path) {
    return std::filesystem::path(path).filename().string();
}

}  // namespace

bool TerrainActions::import_png(const std::string& path) {
    return stage(
        [path](TerrainModel& model) { return model.import_png(path); },
        "Import " + file_name(path));
}

bool TerrainActions::import_mesh(const std::string& path) {
    return stage(
        [path](TerrainModel& model) { return model.import_mesh(path); },
        "Import " + file_name(path));
}

bool TerrainActions::generate(GenerateSettings settings) {
    return stage(
        [settings](TerrainModel& model) { return model.generate(settings); },
        "Generate terrain");
}

bool TerrainActions::export_png(const std::string& path) {
    return run([path](TerrainModel& model) {
        model.export_png(path);
        return true;
    });
}

bool TerrainActions::apply_pending() {
    TerrainModel* model = model_();
    if (!pending_.has_value() || model == nullptr) {
        return false;
    }

    model->apply(*pending_,
                 pending_label_.value_or("Apply heights"));
    discard();
    return true;
}

void TerrainActions::discard() {
    pending_.reset();
    pending_label_.reset();
}

bool TerrainActions::stage(std::function<HeightGrid(TerrainModel&)> make,
                           std::string label) {
    return run([this, make = std::move(make),
                label = std::move(label)](TerrainModel& model) {
        pending_ = make(model);
        pending_label_ = label;
        return true;
    });
}

bool TerrainActions::run(
    const std::function<bool(TerrainModel&)>& operation) {
    error_.reset();
    TerrainModel* model = model_();
    if (model == nullptr) {
        error_ = "No outdoor level shown";
        return false;
    }

    try {
        return operation(*model);
    } catch (const std::exception& e) {
        error_ = e.what();
        return false;
    }
}

}  // namespace skynet::editor
