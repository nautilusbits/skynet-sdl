#pragma once

// Port of SkyNet.Edit/TerrainEdit.cs: the terrain of one open outdoor map for
// the editor's Landscape tools: its WLD (WldFile, any size) with heights, tiles
// and their turns, every change a step of the document's UndoStack, and what
// changed since the views last looked (take_dirty()). Saved into a mod as
// maps/WLD.NNN (MapTerrains), which the game then stands the map on (drawn
// ground and collision).
//
//   brush dab -> TerrainCommand (byte diffs, merged per stroke) -> UndoStack
//                                                          -> changed / dirty
//   save -> mods/<mod>/maps/WLD.NNN -> game: GameData::load_wld
//
// Coordinates: corner (col, row), row 0 north; world x = col * cell_size, DOS
// z = (height() - row) * cell_size (render z = -DOS z). Heights are world
// units, Y up.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/editor/undo_stack.h"
#include "formats/wld_file.h"
#include "formats/wld_terrain.h"

namespace skynet::formats {
class GameData;
}

namespace skynet::editor {

class TerrainBrushes;

/// A cell tile's turn (WLD layer 2 bits 6 and 7).
enum class TileTurn : std::uint8_t {
    None = 0,
    Quarter = 0x40,
    Half = 0x80,
    ThreeQuarters = 0xC0,
};

/// A rectangle of the grid in corners (or cells): columns col.. and rows
/// row..
struct GridRect {
    int col = 0;
    int row = 0;
    int width = 0;
    int height = 0;

    bool is_empty() const { return width <= 0 || height <= 0; }
    int end_col() const { return col + width; }
    int end_row() const { return row + height; }

    /// The smallest rectangle holding both (an empty one adds nothing).
    GridRect unite(const GridRect& other) const;

    /// This rectangle grown by `n` on every side and cut to `w` x `h`.
    GridRect grow(int n, int w, int h) const;
};

bool operator==(const GridRect& a, const GridRect& b);
bool operator!=(const GridRect& a, const GridRect& b);

/// Byte changes of the WLD layers of a grid `width` corners wide: per (layer,
/// index) the first before and the latest after, and the box round them.
/// Editor-internal (the C# file's internal TerrainDiff): the brushes build one
/// per dab and TerrainEdit::execute records it.
class TerrainDiff {
public:
    struct Entry {
        formats::WldLayer layer;
        int index;
        std::uint8_t before;
        std::uint8_t after;
    };

    explicit TerrainDiff(int width) : width_(width) {}

    bool is_empty() const { return bytes_.empty(); }

    /// The corners / cells the diff touches.
    const GridRect& box() const { return box_; }

    /// The byte changes in insertion order of their keys.
    std::vector<Entry> entries() const;

    /// Records (col, row) of `layer` going from `before` to `after`; nothing
    /// when they are equal.
    void add(formats::WldLayer layer, int col, int row, std::uint8_t before,
             std::uint8_t after);

    /// Takes in `next`, a diff done after this one: its afters win, this one's
    /// befores stay.
    void absorb(const TerrainDiff& next);

private:
    int width_;
    std::map<std::pair<formats::WldLayer, int>,
             std::pair<std::uint8_t, std::uint8_t>>
        bytes_;
    GridRect box_;
};

/// The terrain of one open outdoor map: its WLD with heights, tiles and their
/// turns, every change an undo step, and the cells changed since the views
/// last looked.
class TerrainEdit {
public:
    static constexpr double cell_size = formats::WldTerrain::world_per_cell;

    /// Tiles a cell can take (TEXTURE.302 records 0-63).
    static constexpr int tile_count = 0x3F + 1;

    /// MAP.`map`'s terrain as the game would load it (a mounted mod's, else the
    /// data folder's); null when there is none or it does not read.
    static std::unique_ptr<TerrainEdit> open(formats::GameData& data, int map,
                                             retroeng::editor::UndoStack*
                                                 history = nullptr);

    /// A flat terrain of `width` x `height` corners for a new map.
    static std::unique_ptr<TerrainEdit> create(
        int map, int width = formats::WldTerrain::grid_w,
        int height = formats::WldTerrain::grid_h,
        retroeng::editor::UndoStack* history = nullptr);

    /// `file` is taken over; `history` (null: a stack of this terrain's own) is
    /// the undo history every change goes on.
    TerrainEdit(int map, formats::WldFile file,
                retroeng::editor::UndoStack* history = nullptr);
    ~TerrainEdit();

    TerrainEdit(const TerrainEdit&) = delete;
    TerrainEdit& operator=(const TerrainEdit&) = delete;

    /// The map number (the file is WLD.NNN).
    int map() const { return map_; }

    /// The undo stack every change goes on.
    retroeng::editor::UndoStack& history() { return *history_; }
    const retroeng::editor::UndoStack& history() const { return *history_; }

    /// The sculpt and paint brushes over this terrain.
    TerrainBrushes& brushes();
    const TerrainBrushes& brushes() const;

    /// Corners per row.
    int width() const { return file_.width(); }

    /// Rows of corners.
    int height() const { return file_.height(); }

    /// The highest height a corner can take (the curve's last entry).
    static double max_height();

    /// Raised after every change, undo and redo with the corners / cells it
    /// touched.
    std::function<void(const GridRect&)> changed;

    /// True when the terrain differs from what was loaded or last saved.
    bool is_changed();

    /// The height curve index (0-127) at corner (col, row).
    int height_index(int col, int row) const;

    /// The height at corner (col, row), world units.
    double corner_height(int col, int row) const;

    /// The tile (0-63) of cell (col, row) as stored (the game smooths tile
    /// edges when it loads).
    int tile(int col, int row) const;

    /// The turn of cell (col, row)'s tile.
    TileTurn turn(int col, int row) const;

    /// The raw byte of any layer at (col, row).
    std::uint8_t raw(formats::WldLayer layer, int col, int row) const;

    /// The corner nearest world (x, DOS z), clamped into the grid.
    std::pair<int, int> corner_at(double x, double z) const;

    /// The cell under world (x, DOS z), clamped into the grid.
    std::pair<int, int> cell_at(double x, double z) const;

    /// World (x, DOS z) of corner (col, row).
    std::pair<double, double> world_of(double col, double row) const;

    /// The ground height at world (x, DOS z), split NW-SE as the game draws it.
    double height_at(double x, double z) const;

    /// The curve index nearest `height`; `keep` wins a tie of equal heights
    /// (the curve repeats values), so an unchanged height keeps its byte.
    static int index_for(double height, int keep = -1);

    /// The terrain as the game parses it (tile smoothing included), for
    /// drawing and collision; null for a size the game does not take (not
    /// 256 x 256). Cached until the next change.
    const formats::WldTerrain* to_wld();

    /// The WLD file's bytes (unedited: the file as read, byte for byte).
    std::vector<std::uint8_t> to_bytes() const;

    /// What changed since the last call, in cells, grown by one for the corner
    /// normals: rebuild the ground chunks and collision it touches. Empty when
    /// nothing did.
    GridRect take_dirty();

    /// The chunks (of `chunk_cells` cells a side) `cells` touches.
    static std::vector<std::pair<int, int>> chunks_of(const GridRect& cells,
                                                     int chunk_cells);

    /// Sets every corner height from `heights` (row-major, width() x height(),
    /// world units) as one undo step; null entries stay.
    void set_heights(const std::vector<std::optional<double>>& heights,
                     const std::string& label);

    /// Sets every cell's tile from `tiles` (row-major, width() x height(); the
    /// turn kept) as one undo step; null entries stay.
    void set_tiles(const std::vector<std::optional<int>>& tiles,
                   const std::string& label);

    /// Heights and tiles (either may be null) as one undo step.
    void apply(const std::vector<std::optional<double>>* heights,
               const std::vector<std::optional<int>>* tiles,
               const std::string& label);

    /// Sets cell (col, row)'s tile and turn as one undo step.
    void set_tile(int col, int row, int tile,
                  TileTurn turn = TileTurn::None);

    /// Turns cell (col, row)'s tile a quarter clockwise (the format has no
    /// per-cell diagonal: every cell splits NW-SE; a tile's turn is what a
    /// cell can flip).
    void turn_tile(int col, int row);

    /// Writes the terrain into `mod_folder` as maps/WLD.NNN (replacing it at
    /// once) and makes this the saved state; the path written.
    std::string save(const std::string& mod_folder);

    /// Writes the terrain into `mod_folder` (a play-test's scratch mod)
    /// without moving the saved state; the path written.
    std::string write_copy(const std::string& mod_folder);

    /// The terrain made `bytes` (a WLD write_copy() wrote: an autosave's) as a
    /// step applied but not on the history, for the caller to record (null:
    /// nothing differs). std::runtime_error when the bytes do not read or are
    /// another size.
    std::unique_ptr<retroeng::editor::UndoCommand> restore(
        const std::vector<std::uint8_t>& bytes, const std::string& label);

    /// The layer-0 byte for `height` at a corner: the nearest curve index, the
    /// flag bit kept.
    std::uint8_t height_byte(int col, int row, double height) const;

    static std::uint8_t tile_byte(int tile, TileTurn turn);

    /// Runs `diff` as a step; with `merge` it joins the previous step of the
    /// same key while the merge window is open (one brush stroke = one undo
    /// step).
    void execute(TerrainDiff diff, const std::string& label,
                 const void* merge);

private:
    friend class TerrainCommand;

    void put(const TerrainDiff& diff, bool after);

    static constexpr int height_mask = 0x7F;
    static constexpr int flag_mask = 0x80;
    static constexpr int tile_mask = 0x3F;
    static constexpr int turn_mask = 0xC0;

    int map_;
    formats::WldFile file_;
    std::vector<std::uint8_t> saved_;
    GridRect dirty_;
    std::optional<formats::WldTerrain> shown_;
    int version_ = 0;
    struct ChangedState {
        int version = -1;
        bool value = false;
    } changed_state_;
    std::unique_ptr<retroeng::editor::UndoStack> owned_history_;
    retroeng::editor::UndoStack* history_ = nullptr;
    std::unique_ptr<TerrainBrushes> brushes_;
};

}  // namespace skynet::editor
