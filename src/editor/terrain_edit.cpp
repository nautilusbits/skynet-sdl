#include "editor/terrain_edit.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

#include "editor/terrain_brush.h"
#include "formats/game_data.h"
#include "assets/mods/map_terrains.h"

#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif

namespace skynet::editor {

namespace {

namespace fs = std::filesystem;

}  // namespace

GridRect GridRect::unite(const GridRect& other) const {
    if (is_empty()) {
        return other;
    }
    if (other.is_empty()) {
        return *this;
    }
    const int c = std::min(col, other.col);
    const int r = std::min(row, other.row);
    return GridRect{c, r, std::max(end_col(), other.end_col()) - c,
                    std::max(end_row(), other.end_row()) - r};
}

GridRect GridRect::grow(int n, int w, int h) const {
    if (is_empty()) {
        return *this;
    }
    const int c0 = std::max(col - n, 0);
    const int r0 = std::max(row - n, 0);
    const int c1 = std::min(end_col() + n, w);
    const int r1 = std::min(end_row() + n, h);
    return GridRect{c0, r0, c1 - c0, r1 - r0};
}

bool operator==(const GridRect& a, const GridRect& b) {
    return a.col == b.col && a.row == b.row && a.width == b.width &&
           a.height == b.height;
}

bool operator!=(const GridRect& a, const GridRect& b) { return !(a == b); }

std::vector<TerrainDiff::Entry> TerrainDiff::entries() const {
    std::vector<Entry> result;
    result.reserve(bytes_.size());
    for (const auto& [key, value] : bytes_) {
        result.push_back(Entry{key.first, key.second, value.first, value.second});
    }
    return result;
}

void TerrainDiff::add(formats::WldLayer layer, int col, int row,
                      std::uint8_t before, std::uint8_t after) {
    if (before == after) {
        return;
    }
    bytes_[{layer, row * width_ + col}] = {before, after};
    box_ = box_.unite(GridRect{col, row, 1, 1});
}

void TerrainDiff::absorb(const TerrainDiff& next) {
    for (const auto& [key, value] : next.bytes_) {
        const auto mine = bytes_.find(key);
        bytes_[key] = mine != bytes_.end() ? std::pair<std::uint8_t, std::uint8_t>{
                                                mine->second.first, value.second}
                                           : value;
    }
    box_ = box_.unite(next.box_);
}

/// One undo step: byte changes of the layers; merges the next step of the same
/// stroke.
class TerrainCommand final : public retroeng::editor::UndoCommand {
public:
    TerrainCommand(TerrainEdit& terrain, TerrainDiff diff, std::string label,
                   const void* merge)
        : terrain_(terrain),
          diff_(std::move(diff)),
          merge_(merge),
          label_(std::move(label)) {}

    std::string label() const override { return label_; }

    void do_it() override { terrain_.put(diff_, true); }

    void undo() override { terrain_.put(diff_, false); }

    bool try_merge(const UndoCommand& next) override {
        if (merge_ == nullptr) {
            return false;
        }
        const auto* command = dynamic_cast<const TerrainCommand*>(&next);
        if (command == nullptr || command->merge_ != merge_ ||
            &command->terrain_ != &terrain_) {
            return false;
        }
        diff_.absorb(command->diff_);
        return true;
    }

private:
    TerrainEdit& terrain_;
    TerrainDiff diff_;
    const void* merge_;
    std::string label_;
};

std::unique_ptr<TerrainEdit> TerrainEdit::open(
    formats::GameData& data, int map,
    retroeng::editor::UndoStack* history) {
    std::optional<std::vector<std::uint8_t>> bytes = data.wld_bytes(map);
    if (!bytes.has_value()) {
        return nullptr;
    }
    std::optional<formats::WldFile> file =
        formats::WldFile::read(formats::ByteSpan(*bytes));
    if (!file.has_value()) {
        return nullptr;
    }
    return std::unique_ptr<TerrainEdit>(
        new TerrainEdit(map, std::move(*file), history));
}

std::unique_ptr<TerrainEdit> TerrainEdit::create(
    int map, int width, int height, retroeng::editor::UndoStack* history) {
    return std::unique_ptr<TerrainEdit>(
        new TerrainEdit(map, formats::WldFile::create(width, height), history));
}

TerrainEdit::TerrainEdit(int map, formats::WldFile file,
                         retroeng::editor::UndoStack* history)
    : map_(map), file_(std::move(file)), saved_(file_.write()) {
    if (history != nullptr) {
        history_ = history;
    } else {
        owned_history_ = std::make_unique<retroeng::editor::UndoStack>();
        history_ = owned_history_.get();
    }
    brushes_ = std::make_unique<TerrainBrushes>(*this);
}

TerrainEdit::~TerrainEdit() = default;

TerrainBrushes& TerrainEdit::brushes() { return *brushes_; }

const TerrainBrushes& TerrainEdit::brushes() const { return *brushes_; }

double TerrainEdit::max_height() {
    return static_cast<double>(
        formats::WldTerrain::height_curve()[height_mask]);
}

bool TerrainEdit::is_changed() {
    if (changed_state_.version != version_) {
        const std::vector<std::uint8_t> bytes = file_.write();
        changed_state_ = ChangedState{version_, bytes != saved_};
    }
    return changed_state_.value;
}

int TerrainEdit::height_index(int col, int row) const {
    return file_.get(formats::WldLayer::Height, col, row) & height_mask;
}

double TerrainEdit::corner_height(int col, int row) const {
    return static_cast<double>(
        formats::WldTerrain::height_curve()[static_cast<std::size_t>(
            height_index(col, row))]);
}

int TerrainEdit::tile(int col, int row) const {
    return file_.get(formats::WldLayer::Tile, col, row) & tile_mask;
}

TileTurn TerrainEdit::turn(int col, int row) const {
    return static_cast<TileTurn>(
        file_.get(formats::WldLayer::Tile, col, row) & turn_mask);
}

std::uint8_t TerrainEdit::raw(formats::WldLayer layer, int col,
                              int row) const {
    return file_.get(layer, col, row);
}

std::pair<int, int> TerrainEdit::corner_at(double x, double z) const {
    return {std::clamp(static_cast<int>(std::nearbyint(x / cell_size)), 0,
                       width() - 1),
            std::clamp(
                static_cast<int>(std::nearbyint(height() - z / cell_size)), 0,
                height() - 1)};
}

std::pair<int, int> TerrainEdit::cell_at(double x, double z) const {
    return {std::clamp(static_cast<int>(std::floor(x / cell_size)), 0,
                       width() - 1),
            std::clamp(
                static_cast<int>(std::floor(height() - z / cell_size)), 0,
                height() - 1)};
}

std::pair<double, double> TerrainEdit::world_of(double col, double row) const {
    return {col * cell_size, (height() - row) * cell_size};
}

double TerrainEdit::height_at(double x, double z) const {
    const double fx = x / cell_size;
    const double fz = height() - z / cell_size;
    const int c = std::clamp(static_cast<int>(std::floor(fx)), 0, width() - 1);
    const int r = std::clamp(static_cast<int>(std::floor(fz)), 0, height() - 1);
    const double u = std::clamp(fx - c, 0.0, 1.0);
    const double v = std::clamp(fz - r, 0.0, 1.0);
    const int c1 = std::min(c + 1, width() - 1);
    const int r1 = std::min(r + 1, height() - 1);
    const double nw = corner_height(c, r);
    const double ne = corner_height(c1, r);
    const double sw = corner_height(c, r1);
    const double se = corner_height(c1, r1);
    return u >= v ? nw + u * (ne - nw) + v * (se - ne)
                  : nw + v * (sw - nw) + u * (se - sw);
}

int TerrainEdit::index_for(double height, int keep) {
    const auto& curve = formats::WldTerrain::height_curve();
    const double h = std::clamp(height, 0.0, max_height());
    int best = 0;
    for (int i = 1; i < static_cast<int>(curve.size()); ++i) {
        if (std::abs(static_cast<double>(curve[static_cast<std::size_t>(i)]) -
                     h) <
            std::abs(static_cast<double>(curve[static_cast<std::size_t>(best)]) -
                     h)) {
            best = i;
        }
    }
    return keep >= 0 && keep < static_cast<int>(curve.size()) &&
                   curve[static_cast<std::size_t>(keep)] ==
                       curve[static_cast<std::size_t>(best)]
               ? keep
               : best;
}

const formats::WldTerrain* TerrainEdit::to_wld() {
    if (!shown_.has_value()) {
        const std::vector<std::uint8_t> bytes = file_.write();
        shown_ = formats::WldTerrain::parse(formats::ByteSpan(bytes));
    }
    return shown_.has_value() ? &*shown_ : nullptr;
}

std::vector<std::uint8_t> TerrainEdit::to_bytes() const { return file_.write(); }

GridRect TerrainEdit::take_dirty() {
    const GridRect dirty = dirty_.grow(1, width(), height());
    dirty_ = GridRect{};
    return dirty;
}

std::vector<std::pair<int, int>> TerrainEdit::chunks_of(
    const GridRect& cells, int chunk_cells) {
    std::vector<std::pair<int, int>> result;
    if (cells.is_empty()) {
        return result;
    }
    for (int cy = cells.row / chunk_cells;
         cy <= (cells.end_row() - 1) / chunk_cells; ++cy) {
        for (int cx = cells.col / chunk_cells;
             cx <= (cells.end_col() - 1) / chunk_cells; ++cx) {
            result.emplace_back(cx, cy);
        }
    }
    return result;
}

void TerrainEdit::set_heights(
    const std::vector<std::optional<double>>& heights,
    const std::string& label) {
    apply(&heights, nullptr, label);
}

void TerrainEdit::set_tiles(const std::vector<std::optional<int>>& tiles,
                            const std::string& label) {
    apply(nullptr, &tiles, label);
}

void TerrainEdit::apply(const std::vector<std::optional<double>>* heights,
                        const std::vector<std::optional<int>>* tiles,
                        const std::string& label) {
    const int size = width() * height();
    if ((heights != nullptr && static_cast<int>(heights->size()) != size) ||
        (tiles != nullptr && static_cast<int>(tiles->size()) != size)) {
        const std::size_t count =
            heights != nullptr ? heights->size() : tiles->size();
        throw std::invalid_argument(
            std::to_string(count) + " values for " + std::to_string(width()) +
            " x " + std::to_string(height()) + " corners");
    }

    TerrainDiff diff(width());
    for (int row = 0; row < height(); ++row) {
        for (int col = 0; col < width(); ++col) {
            const int i = row * width() + col;
            if (heights != nullptr &&
                (*heights)[static_cast<std::size_t>(i)].has_value()) {
                diff.add(formats::WldLayer::Height, col, row,
                         raw(formats::WldLayer::Height, col, row),
                         height_byte(col, row,
                                     *(*heights)[static_cast<std::size_t>(i)]));
            }
            if (tiles != nullptr &&
                (*tiles)[static_cast<std::size_t>(i)].has_value()) {
                diff.add(formats::WldLayer::Tile, col, row,
                         raw(formats::WldLayer::Tile, col, row),
                         tile_byte(*(*tiles)[static_cast<std::size_t>(i)],
                                   turn(col, row)));
            }
        }
    }

    execute(std::move(diff), label, nullptr);
}

void TerrainEdit::set_tile(int col, int row, int tile, TileTurn turn_value) {
    TerrainDiff diff(width());
    diff.add(formats::WldLayer::Tile, col, row,
             raw(formats::WldLayer::Tile, col, row),
             tile_byte(tile, turn_value));
    execute(std::move(diff), "Tile " + std::to_string(tile), nullptr);
}

void TerrainEdit::turn_tile(int col, int row) {
    const int next =
        (((static_cast<int>(turn(col, row)) >> 6) + 1) & 3) << 6;
    TerrainDiff diff(width());
    diff.add(formats::WldLayer::Tile, col, row,
             raw(formats::WldLayer::Tile, col, row),
             tile_byte(tile(col, row), static_cast<TileTurn>(next)));
    execute(std::move(diff), "Turn tile", nullptr);
}

std::string TerrainEdit::save(const std::string& mod_folder) {
    const std::string path = write_copy(mod_folder);
    saved_ = file_.write();
    ++version_;
    return path;
}

std::string TerrainEdit::write_copy(const std::string& mod_folder) {
    const fs::path path =
        fs::path(mod_folder) / fs::path(mods::MapTerrains::path_of(map_));
    fs::create_directories(path.parent_path());
    const fs::path temp = path.string() + ".tmp";
    const std::vector<std::uint8_t> bytes = file_.write();
    {
        std::ofstream stream(temp, std::ios::binary | std::ios::trunc);
        if (!stream) {
            throw std::runtime_error("cannot write " + temp.string());
        }
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        if (!stream) {
            throw std::runtime_error("cannot write " + temp.string());
        }
    }
    std::error_code error;
    fs::rename(temp, path, error);
    if (error) {
        throw std::runtime_error("cannot write " + path.string() + ": " +
                                 error.message());
    }
    return path.string();
}

std::uint8_t TerrainEdit::height_byte(int col, int row,
                                      double height) const {
    const std::uint8_t old = raw(formats::WldLayer::Height, col, row);
    return static_cast<std::uint8_t>(
        (old & flag_mask) | index_for(height, old & height_mask));
}

std::uint8_t TerrainEdit::tile_byte(int tile, TileTurn turn_value) {
    return static_cast<std::uint8_t>(std::clamp(tile, 0, tile_mask) |
                                     static_cast<int>(turn_value));
}

std::unique_ptr<retroeng::editor::UndoCommand> TerrainEdit::restore(
    const std::vector<std::uint8_t>& bytes, const std::string& label) {
    const std::optional<formats::WldFile> file =
        formats::WldFile::read(formats::ByteSpan(bytes));
    if (!file) {
        throw std::runtime_error("WLD." + std::to_string(map_) +
                                 ": the autosave's terrain does not read");
    }
    if (file->width() != width() || file->height() != height()) {
        throw std::runtime_error("WLD." + std::to_string(map_) +
                                 ": the autosave's terrain is another size");
    }

    // Every byte of every layer that differs, as one diff.
    constexpr formats::WldLayer layers[] = {
        formats::WldLayer::Height, formats::WldLayer::Decoration,
        formats::WldLayer::Tile, formats::WldLayer::Unknown};
    TerrainDiff diff(width());
    for (const formats::WldLayer layer : layers) {
        for (int row = 0; row < height(); ++row) {
            for (int col = 0; col < width(); ++col) {
                diff.add(layer, col, row, file_.get(layer, col, row),
                         file->get(layer, col, row));
            }
        }
    }
    if (diff.is_empty()) {
        return nullptr;
    }

    auto step = std::make_unique<TerrainCommand>(*this, std::move(diff),
                                                 label, nullptr);
    step->do_it();
    return step;
}

void TerrainEdit::execute(TerrainDiff diff, const std::string& label,
                          const void* merge) {
    if (diff.is_empty()) {
        return;
    }
    history_->execute(std::make_unique<TerrainCommand>(
        *this, std::move(diff), label, merge));
}

void TerrainEdit::put(const TerrainDiff& diff, bool after) {
    for (const TerrainDiff::Entry& entry : diff.entries()) {
        file_.layer(entry.layer)[static_cast<std::size_t>(entry.index)] =
            after ? entry.after : entry.before;
    }

    shown_.reset();
    ++version_;
    dirty_ = dirty_.unite(diff.box());
    if (changed) {
        changed(diff.box());
    }
}

}  // namespace skynet::editor
