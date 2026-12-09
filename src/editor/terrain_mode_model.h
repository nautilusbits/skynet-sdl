#pragma once

// Port of SkyNet.Edit/TerrainModeModel.cs: the Terrain mode's TerrainModel
// over the model API's TerrainEdit: render z <-> DOS z (z = -DOS z), per-frame
// amounts <-> per-dab strengths, the dirty box as a list. Imports and the
// generator give a preview grid; apply is TerrainEdit::set_heights (one undo
// step).

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "editor/terrain_mode.h"

namespace skynet::editor {

class TerrainEdit;

class TerrainModeModel final : public TerrainModel {
public:
    explicit TerrainModeModel(TerrainEdit& terrain) : terrain_(&terrain) {}

    int corners() const override;
    float height(int col, int row) const override;
    int tile(int col, int row) override;
    const formats::WldTerrain* ground() override;

    // TerrainBrushes opens a stroke on its first dab.
    void begin_stroke(const std::string& label) override;
    void dab(const BrushDab& dab) override;
    void end_stroke() override;

    std::vector<GridRect> take_dirty() override;

    HeightGrid import_png(const std::string& path) override;
    void export_png(const std::string& path) override;
    HeightGrid import_mesh(const std::string& path) override;
    HeightGrid generate(GenerateSettings settings) override;
    void apply(const HeightGrid& grid, const std::string& label) override;

    int map() const override;
    std::optional<std::vector<std::uint8_t>> edited() override;
    std::optional<std::string> save(const std::string& mod_folder) override;
    void write_copy(const std::string& mod_folder) override;

private:
    /// Heights as a preview grid; a null keeps the corner's height now.
    HeightGrid grid(const std::vector<double>& values);
    HeightGrid grid(const std::vector<std::optional<double>>& values);

    TerrainEdit* terrain_;
};

}  // namespace skynet::editor
