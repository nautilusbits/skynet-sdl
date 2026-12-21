// A potentially visible set of floor cells: the bake, the cache and the
// lookups (see cell_pvs.h).

#include "world/visibility/cell_pvs.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <exception>
#include <iterator>
#include <map>
#include <mutex>
#include <stdexcept>
#include <utility>

#include "retroeng/core/file_io.h"
#include "retroeng/core/job_system.h"
#include "retroeng/core/log.h"
#include "world/navigation/nav_mesh.h"

namespace skynet::visibility {

namespace {

using retroeng::Vec3;
using retroeng::physics::Box;
using retroeng::physics::CollisionWorld;
using retroeng::physics::Hit;

constexpr const char* folder = "pvs";
constexpr const char* extension = ".pvs";
constexpr std::uint32_t magic = 0x53565050u;  // "PPVS"
/// Bumped whenever the bake's rules or the file change.
constexpr std::uint32_t version = 1;

constexpr int bits_per_word = 64;
/// A key's axis: 21 bits, biased so negative boxes fit.
constexpr int key_bits = 21;
constexpr int key_bias = 1 << (key_bits - 1);

/// A surface flatter than this (|normal.y|) may be a floor.
constexpr float floor_normal = 0.5f;
/// The probes stand off the 64-unit grid DOS maps are built on, so no ray
/// runs down an edge between two triangles.
constexpr float probe_offset = 27.3f;
/// The least room over a floor that makes it one (a slab's underside has
/// its own thickness only).
constexpr float least_headroom = 48.0f;
/// How far up a floor's headroom is looked for.
constexpr float headroom_reach = 4096.0f;
/// A ray down steps this far past each surface it met.
constexpr float step_past = 0.5f;
/// The most surfaces one ray down passes through.
constexpr int most_layers = 64;
/// The samples over a floor, feet to a tall robot's head (the eye stands at
/// 75); each kept this far under the ceiling.
constexpr float sample_heights[] = {16.0f, 40.0f, 75.0f, 110.0f, 144.0f};
constexpr float ceiling_clear = 8.0f;
/// The samples of a cell its rays start from (spread over the cell; fewer
/// let a slot between two rooms slip, tests/gameplay/robot_cull_tests.cpp).
constexpr int ray_samples = 96;
/// A ray stops this short of its end (a sample on a surface).
constexpr float ray_slack = 1.0f;
/// How many boxes under a point cell_at() looks for a floor.
constexpr int reach_down = 3;
/// A point this far under its cell's lowest floor still stands on it (a
/// robot sunk into a ramp).
constexpr float under_floor = 32.0f;
/// A point this far over its cell's highest sample is in none (a flyer, a
/// vent over the ceiling).
constexpr float over_top = 160.0f;

int box_of(float v) {
    return static_cast<int>(std::floor(v / CellPvs::cell));
}

/// The probe square (probe_step wide) a coordinate lies in.
int square_of(float v) {
    return static_cast<int>(std::floor(v / CellPvs::probe_step));
}

/// One floor met by a ray down: where, and the room over it.
struct Floor {
    Vec3 at;
    float headroom = 0.0f;
};

Box world_box(const CollisionWorld& world) {
    Box box = Box::empty();
    for (const retroeng::physics::TriangleSource* source : world.sources()) {
        const Box part = source->bounds();
        if (part.is_empty()) {
            continue;
        }
        box.min = retroeng::min(box.min, part.min);
        box.max = retroeng::max(box.max, part.max);
    }
    return box;
}

/// Every floor under the column at (x, z): surfaces flat enough with room
/// over them, top down.
void floors_at(CollisionWorld& world, CollisionWorld::QueryContext& context,
               const Box& box, float x, float z, std::vector<Floor>& into) {
    const Vec3 down{0.0f, -1.0f, 0.0f};
    const Vec3 up{0.0f, 1.0f, 0.0f};
    float y = box.max.y + 1.0f;

    for (int layer = 0; layer < most_layers; ++layer) {
        Hit hit;
        const float depth = y - box.min.y + 1.0f;
        if (depth <= 0.0f ||
            !world.raycast(context, Vec3{x, y, z}, down, depth, hit)) {
            return;
        }
        y = hit.point.y - step_past;

        if (std::fabs(hit.normal.y) < floor_normal) {
            continue;
        }

        // The room over it: to the next surface up, or the reach.
        Hit roof;
        const Vec3 above = hit.point + Vec3{0.0f, step_past, 0.0f};
        const float headroom =
            world.raycast(context, above, up, headroom_reach, roof)
                ? roof.time
                : headroom_reach;
        // Too low to stand in, or a roof under the open sky (outside).
        if (headroom < least_headroom || headroom >= headroom_reach) {
            continue;
        }
        into.push_back(Floor{hit.point, headroom});
    }
}

/// Whether nothing stands between `a` and `b`.
bool clear(CollisionWorld& world, CollisionWorld::QueryContext& context,
           const Vec3& a, const Vec3& b) {
    const Vec3 d = b - a;
    const float length = d.length();
    if (length <= ray_slack) {
        return true;
    }
    Hit hit;
    return !world.raycast(context, a, d / length, length - ray_slack, hit);
}

/// `count` samples spread over `all` (all of them when fewer). `all` holds
/// each floor's heights in a row: the i-th pick steps i heights on, so the
/// picks cycle through the heights (feet, middle, head, feet ...).
std::vector<Vec3> spread(const std::vector<Vec3>& all, int count) {
    if (static_cast<int>(all.size()) <= count) {
        return all;
    }
    constexpr std::size_t heights = std::size(sample_heights);
    std::vector<Vec3> out;
    out.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        const std::size_t step = static_cast<std::size_t>(i);
        const std::size_t at =
            (step * all.size() / static_cast<std::size_t>(count) +
             step % heights) %
            all.size();
        out.push_back(all[at]);
    }
    return out;
}

void set_bit(std::vector<std::uint64_t>& words, std::size_t row_start,
             int bit) {
    words[row_start + static_cast<std::size_t>(bit / bits_per_word)] |=
        std::uint64_t{1} << (bit % bits_per_word);
}

bool has_bit(const std::vector<std::uint64_t>& words, std::size_t row_start,
             int bit) {
    return (words[row_start + static_cast<std::size_t>(bit / bits_per_word)] >>
            (bit % bits_per_word)) &
           1u;
}

long long ms_since(std::chrono::steady_clock::time_point started) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - started)
        .count();
}

// Little-endian bytes for the cache file.
struct Writer {
    std::vector<std::uint8_t> bytes;

    void u32(std::uint32_t v) {
        for (int i = 0; i < 4; ++i) {
            bytes.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xFFu));
        }
    }
    void u64(std::uint64_t v) {
        for (int i = 0; i < 8; ++i) {
            bytes.push_back(static_cast<std::uint8_t>((v >> (i * 8)) & 0xFFu));
        }
    }
    void f32(float v) {
        std::uint32_t b = 0;
        std::memcpy(&b, &v, sizeof(b));
        u32(b);
    }
};

struct Reader {
    const std::vector<std::uint8_t>& bytes;
    std::size_t at = 0;

    std::uint64_t take(int count) {
        if (at + static_cast<std::size_t>(count) > bytes.size()) {
            throw std::runtime_error("truncated");
        }
        std::uint64_t v = 0;
        for (int i = 0; i < count; ++i) {
            v |= std::uint64_t{bytes[at++]} << (i * 8);
        }
        return v;
    }
    std::uint32_t u32() { return static_cast<std::uint32_t>(take(4)); }
    std::uint64_t u64() { return take(8); }
    float f32() {
        const std::uint32_t b = u32();
        float v = 0.0f;
        std::memcpy(&v, &b, sizeof(v));
        return v;
    }
};

/// The sets made or loaded this run, by the hash of their collision.
class Kept {
public:
    /// Past this many sets the oldest are let go (all at once).
    static constexpr std::size_t most = 64;

    static std::shared_ptr<const CellPvs> find(std::uint64_t source) {
        const std::lock_guard<std::mutex> lock(mutex());
        const auto found = sets().find(source);
        return found != sets().end() ? found->second : nullptr;
    }

    static void add(const std::shared_ptr<const CellPvs>& pvs) {
        const std::lock_guard<std::mutex> lock(mutex());
        if (sets().size() >= most) {
            sets().clear();
        }
        sets()[pvs->source()] = pvs;
    }

private:
    static std::mutex& mutex() {
        static std::mutex m;
        return m;
    }
    static std::unordered_map<std::uint64_t, std::shared_ptr<const CellPvs>>&
    sets() {
        static std::unordered_map<std::uint64_t,
                                  std::shared_ptr<const CellPvs>>
            kept;
        return kept;
    }
};

}  // namespace

std::int64_t CellPvs::key_of(int x, int y, int z) {
    const auto part = [](int v) {
        return static_cast<std::int64_t>(v + key_bias) &
               ((std::int64_t{1} << key_bits) - 1);
    };
    return (part(x) << (2 * key_bits)) | (part(y) << key_bits) | part(z);
}

void CellPvs::index_keys() {
    index_.clear();
    index_.reserve(keys_.size());
    for (std::size_t i = 0; i < keys_.size(); ++i) {
        index_.emplace(keys_[i], static_cast<int>(i));
    }
}

std::shared_ptr<const CellPvs> CellPvs::bake(CollisionWorld& world) {
    auto pvs = std::make_shared<CellPvs>();
    pvs->source_ = navigation::NavMesh::hash(world);
    const Box box = world_box(world);
    if (box.is_empty()) {
        return pvs;
    }

    retroeng::JobSystem& jobs = retroeng::JobSystem::shared();

    // The floors, one probe column each, a row of columns a job.
    const float x0 = std::floor(box.min.x / cell) * cell + probe_offset;
    const float z0 = std::floor(box.min.z / cell) * cell + probe_offset;
    const int columns_x =
        static_cast<int>(std::ceil((box.max.x - x0) / probe_step)) + 1;
    const int columns_z =
        static_cast<int>(std::ceil((box.max.z - z0) / probe_step)) + 1;
    std::vector<std::vector<Floor>> rows(static_cast<std::size_t>(columns_x));
    jobs.parallel_for(columns_x, 1, [&](int i) {
        CollisionWorld::QueryContext context;
        const float x = x0 + static_cast<float>(i) * probe_step;
        for (int j = 0; j < columns_z; ++j) {
            const float z = z0 + static_cast<float>(j) * probe_step;
            floors_at(world, context, box, x, z,
                      rows[static_cast<std::size_t>(i)]);
        }
    });

    // The samples by cell (ordered: the same map bakes the same file).
    std::map<std::int64_t, std::vector<Vec3>> cells;
    for (const std::vector<Floor>& row : rows) {
        for (const Floor& floor : row) {
            const std::int64_t key = key_of(box_of(floor.at.x),
                                            box_of(floor.at.y),
                                            box_of(floor.at.z));
            pvs->squares_.insert(key_of(square_of(floor.at.x),
                                        box_of(floor.at.y),
                                        square_of(floor.at.z)));
            std::vector<Vec3>& samples = cells[key];
            for (const float height : sample_heights) {
                const float h = std::min(height, floor.headroom - ceiling_clear);
                samples.push_back(floor.at + Vec3{0.0f, h, 0.0f});
            }
        }
    }

    const int n = static_cast<int>(cells.size());
    std::vector<std::vector<Vec3>> picks;
    picks.reserve(cells.size());
    for (const auto& [key, samples] : cells) {
        pvs->keys_.push_back(key);
        float top = samples.front().y;
        float bottom = samples.front().y;
        for (const Vec3& s : samples) {
            top = std::max(top, s.y);
            bottom = std::min(bottom, s.y);
        }
        pvs->tops_.push_back(top);
        pvs->bottoms_.push_back(bottom - sample_heights[0]);
        picks.push_back(spread(samples, ray_samples));
    }
    pvs->index_keys();
    pvs->words_ = (n + bits_per_word - 1) / bits_per_word;
    const std::size_t words = static_cast<std::size_t>(pvs->words_);

    // Each pair once (a < b) into a's row; the first clear ray settles it.
    std::vector<std::uint64_t> seen(words * static_cast<std::size_t>(n), 0);
    jobs.parallel_for(n, 1, [&](int a) {
        CollisionWorld::QueryContext context;
        const std::size_t row = static_cast<std::size_t>(a) * words;
        set_bit(seen, row, a);
        for (int b = a + 1; b < n; ++b) {
            bool sees = false;
            for (const Vec3& from : picks[static_cast<std::size_t>(a)]) {
                for (const Vec3& to : picks[static_cast<std::size_t>(b)]) {
                    if (clear(world, context, from, to)) {
                        sees = true;
                        break;
                    }
                }
                if (sees) {
                    break;
                }
            }
            if (sees) {
                set_bit(seen, row, b);
            }
        }
    });

    // Mirrored: b sees a.
    for (int a = 0; a < n; ++a) {
        for (int b = a + 1; b < n; ++b) {
            if (has_bit(seen, static_cast<std::size_t>(a) * words, b)) {
                set_bit(seen, static_cast<std::size_t>(b) * words, a);
            }
        }
    }

    // Each cell's neighbours (the 27 boxes round it, itself included).
    std::vector<std::vector<int>> near(static_cast<std::size_t>(n));
    for (int c = 0; c < n; ++c) {
        const std::int64_t key = pvs->keys_[static_cast<std::size_t>(c)];
        const int mask = (1 << key_bits) - 1;
        const int x = static_cast<int>((key >> (2 * key_bits)) & mask) - key_bias;
        const int y = static_cast<int>((key >> key_bits) & mask) - key_bias;
        const int z = static_cast<int>(key & mask) - key_bias;
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dz = -1; dz <= 1; ++dz) {
                    const auto found =
                        pvs->index_.find(key_of(x + dx, y + dy, z + dz));
                    if (found != pvs->index_.end()) {
                        near[static_cast<std::size_t>(c)].push_back(found->second);
                    }
                }
            }
        }
    }

    // Dilated by one cell: a sampling gap next to a seen cell never hides it.
    pvs->rows_.assign(words * static_cast<std::size_t>(n), 0);
    jobs.parallel_for(n, 8, [&](int a) {
        const std::size_t row = static_cast<std::size_t>(a) * words;
        for (int b = 0; b < n; ++b) {
            if (!has_bit(seen, row, b)) {
                continue;
            }
            for (const int c : near[static_cast<std::size_t>(b)]) {
                set_bit(pvs->rows_, row, c);
            }
        }
    });

    return pvs;
}

std::string CellPvs::path_of(const std::string& cache_folder,
                             const std::string& name) {
    return retroeng::path_join(retroeng::path_join(cache_folder, folder),
                               name + extension);
}

std::shared_ptr<const CellPvs> CellPvs::get(const std::string& name,
                                            CollisionWorld& world,
                                            const std::string& cache_folder) {
    const std::string path =
        cache_folder.empty() ? std::string() : path_of(cache_folder, name);
    const std::uint64_t source = navigation::NavMesh::hash(world);

    // A map entered again this run (a restart, a revisit) takes its set from
    // memory.
    if (std::shared_ptr<const CellPvs> kept = Kept::find(source)) {
        return kept;
    }

    if (!path.empty() && retroeng::file_exists(path)) {
        const std::shared_ptr<CellPvs> cached = load(path);
        if (cached && cached->source_ == source) {
            retroeng::Log::info("Pvs", name + " from " +
                                           retroeng::path_file_name(path));
            Kept::add(cached);
            return cached;
        }
    }

    const auto started = std::chrono::steady_clock::now();
    std::shared_ptr<const CellPvs> pvs = bake(world);
    Kept::add(pvs);
    retroeng::Log::info("Pvs", (name.empty() ? std::string("cells") : name) +
                                   ": " + std::to_string(pvs->count()) +
                                   " cells baked in " +
                                   std::to_string(ms_since(started)) + " ms");
    if (!path.empty() && !pvs->save(path)) {
        retroeng::Log::warn("Pvs", retroeng::path_file_name(path) +
                                       " not saved");
    }
    return pvs;
}

int CellPvs::cell_at(const Vec3& point) const {
    const int x = box_of(point.x);
    const int y = box_of(point.y);
    const int z = box_of(point.z);
    for (int down = 0; down <= reach_down; ++down) {
        const auto found = index_.find(key_of(x, y - down, z));
        if (found == index_.end()) {
            continue;
        }

        // A floor over the point is another storey's (or the void between).
        const std::size_t at = static_cast<std::size_t>(found->second);
        if (bottoms_[at] > point.y + under_floor) {
            continue;
        }
        if (point.y > tops_[at] + over_top || !floor_near(point, y - down)) {
            return none;
        }
        return found->second;
    }
    return none;
}

bool CellPvs::floor_near(const Vec3& point, int box_y) const {
    return squares_.count(key_of(square_of(point.x), box_y,
                                 square_of(point.z))) != 0;
}

bool CellPvs::sees(int from, int to) const {
    if (from < 0 || to < 0 || from >= count() || to >= count()) {
        return true;
    }
    return has_bit(rows_, static_cast<std::size_t>(from) *
                              static_cast<std::size_t>(words_),
                   to);
}

void CellPvs::add_row(int from, std::vector<std::uint64_t>& into) const {
    if (from < 0 || from >= count()) {
        return;
    }
    const std::size_t start =
        static_cast<std::size_t>(from) * static_cast<std::size_t>(words_);
    for (std::size_t w = 0; w < static_cast<std::size_t>(words_) &&
                            w < into.size();
         ++w) {
        into[w] |= rows_[start + w];
    }
}

void CellPvs::add_near(int from, int reach,
                       std::vector<std::uint64_t>& into) const {
    if (from < 0 || from >= count()) {
        return;
    }
    const std::int64_t key = keys_[static_cast<std::size_t>(from)];
    const int mask = (1 << key_bits) - 1;
    const int x = static_cast<int>((key >> (2 * key_bits)) & mask) - key_bias;
    const int y = static_cast<int>((key >> key_bits) & mask) - key_bias;
    const int z = static_cast<int>(key & mask) - key_bias;

    // The boxes round it, kept when `from` sees them.
    const std::size_t row =
        static_cast<std::size_t>(from) * static_cast<std::size_t>(words_);
    for (int dx = -reach; dx <= reach; ++dx) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dz = -reach; dz <= reach; ++dz) {
                const auto found = index_.find(key_of(x + dx, y + dy, z + dz));
                if (found == index_.end() ||
                    !has_bit(rows_, row, found->second)) {
                    continue;
                }
                set_bit(into, 0, found->second);
            }
        }
    }
}

bool CellPvs::save(const std::string& path) const {
    Writer writer;
    writer.u32(magic);
    writer.u32(version);
    writer.u64(source_);
    writer.u32(static_cast<std::uint32_t>(count()));
    for (std::size_t i = 0; i < keys_.size(); ++i) {
        writer.u64(static_cast<std::uint64_t>(keys_[i]));
        writer.f32(tops_[i]);
        writer.f32(bottoms_[i]);
    }
    for (const std::uint64_t word : rows_) {
        writer.u64(word);
    }
    writer.u32(static_cast<std::uint32_t>(squares_.size()));
    for (const std::int64_t square : squares_) {
        writer.u64(static_cast<std::uint64_t>(square));
    }

    try {
        retroeng::FileWriter file(path);
        file.write(writer.bytes.data(), writer.bytes.size());
        file.close();
    } catch (const std::exception& e) {
        retroeng::Log::warn("Pvs", path + " not saved (" + e.what() + ")");
        return false;
    }
    return true;
}

std::shared_ptr<CellPvs> CellPvs::load(const std::string& path) {
    std::shared_ptr<retroeng::FileHandle> handle =
        retroeng::FileHandle::open_read(path);
    if (!handle || handle->size() < 8) {
        return nullptr;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(handle->size()));
    handle->read_at(0, bytes.data(), bytes.size());

    try {
        Reader reader{bytes};
        if (reader.u32() != magic || reader.u32() != version) {
            return nullptr;
        }
        auto pvs = std::make_shared<CellPvs>();
        pvs->source_ = reader.u64();
        const int n = static_cast<int>(reader.u32());
        for (int i = 0; i < n; ++i) {
            pvs->keys_.push_back(static_cast<std::int64_t>(reader.u64()));
            pvs->tops_.push_back(reader.f32());
            pvs->bottoms_.push_back(reader.f32());
        }
        pvs->words_ = (n + bits_per_word - 1) / bits_per_word;
        const std::size_t total =
            static_cast<std::size_t>(pvs->words_) * static_cast<std::size_t>(n);
        pvs->rows_.reserve(total);
        for (std::size_t w = 0; w < total; ++w) {
            pvs->rows_.push_back(reader.u64());
        }
        const std::uint32_t squares = reader.u32();
        for (std::uint32_t i = 0; i < squares; ++i) {
            pvs->squares_.insert(static_cast<std::int64_t>(reader.u64()));
        }
        pvs->index_keys();
        return pvs;
    } catch (const std::exception& e) {
        retroeng::Log::warn("Pvs", retroeng::path_file_name(path) +
                                       " unreadable (" + e.what() + ")");
        return nullptr;
    }
}

}  // namespace skynet::visibility
