#include "formats/game_data.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

#include "retroeng/core/file_io.h"
#include "formats/wld_fit.h"

namespace skynet::formats {
namespace {

char lower_ascii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

char upper_ascii(char c) {
    return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
}

std::string upper(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        c = upper_ascii(c);
    }
    return result;
}

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (lower_ascii(a[i]) != lower_ascii(b[i])) {
            return false;
        }
    }
    return true;
}

bool starts_with_ci(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() &&
           iequals(text.substr(0, prefix.size()), prefix);
}

bool all_digits(std::string_view text) {
    return !text.empty() &&
           std::all_of(text.begin(), text.end(), [](char c) {
               return c >= '0' && c <= '9';
           });
}

/// C# string.TrimEnd('/', '\\').
std::string trim_sep(std::string_view text) {
    std::size_t end = text.size();
    while (end > 0 && (text[end - 1] == '/' || text[end - 1] == '\\')) {
        --end;
    }
    return std::string(text.substr(0, end));
}

std::optional<std::string> trim_sep_opt(
    const std::optional<std::string>& text) {
    return text ? std::optional<std::string>(trim_sep(std::string_view(*text)))
                : std::nullopt;
}

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' ||
           c == '\v';
}

/// C# string.Trim() for ASCII text.
std::string trim_space(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && is_space(text[begin])) {
        ++begin;
    }
    while (end > begin && is_space(text[end - 1])) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

/// A file name's number as C# interpolates {n:D3}: "044", "-001".
std::string d3(int value) {
    char buffer[32];
    const long long wide = value;
    if (wide < 0) {
        std::snprintf(buffer, sizeof(buffer), "-%03lld", -wide);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%03lld", wide);
    }
    return buffer;
}

bool same_path(std::string_view a, std::string_view b) {
    return iequals(trim_sep(a), trim_sep(b));
}

std::optional<std::vector<std::uint8_t>> read_all(const std::string& path) {
    const auto handle = retroeng::FileHandle::open_read(path);
    std::vector<std::uint8_t> bytes(
        static_cast<std::size_t>(handle->size()));
    if (!bytes.empty()) {
        handle->read_at(0, bytes.data(), bytes.size());
    }
    return bytes;
}

std::mutex resolver_mutex;
GameData::ByteResolver wld_resolver_value;
GameData::ByteResolver map_resolver_value;
GameData::LayerResolver layer_resolver_value;

GameData::ByteResolver get_wld_resolver() {
    const std::lock_guard<std::mutex> lock(resolver_mutex);
    return wld_resolver_value;
}

GameData::ByteResolver get_map_resolver() {
    const std::lock_guard<std::mutex> lock(resolver_mutex);
    return map_resolver_value;
}

GameData::LayerResolver get_layer_resolver() {
    const std::lock_guard<std::mutex> lock(resolver_mutex);
    return layer_resolver_value;
}

}  // namespace

std::optional<std::string> GameDataLocator::find_file(
    const std::optional<std::string>& dir, std::string_view name) {
    if (!dir || dir->empty() || !retroeng::directory_exists(*dir)) {
        return std::nullopt;
    }
    const std::string up = upper(name);
    std::optional<std::string> found;
    for (const std::string& path : retroeng::list_files(*dir)) {
        const std::string file = retroeng::path_file_name(path);
        if (!iequals(file, up)) {
            continue;
        }
        if (file == up) {
            return path;
        }
        if (!found) {
            found = path;
        }
    }
    if (found) {
        return found;
    }
    // A folder that cannot be listed (no entries) may still open files by name.
    const std::string exact =
        retroeng::path_join(*dir, std::string(name));
    return retroeng::file_exists(exact)
               ? std::optional<std::string>(exact)
               : std::nullopt;
}

GameKind GameDataLocator::game_of(const std::optional<std::string>& dir) {
    if (find_file(dir, probe_sky_net)) {
        return GameKind::SkyNet;
    }
    if (find_file(dir, probe_future_shock)) {
        return GameKind::FutureShock;
    }
    return GameKind::None;
}

bool GameDataLocator::has_data(const std::optional<std::string>& dir) {
    return game_of(dir) != GameKind::None;
}

BsaVariant GameDataLocator::variant_for(
    const std::optional<std::string>& dir) {
    return game_of(dir) == GameKind::FutureShock
               ? BsaVariant::FutureShockFull
               : BsaVariant::SkyNetFull;
}

std::string GameDataLocator::map_archive_for(GameKind game) {
    return game == GameKind::FutureShock ? probe_future_shock
                                         : probe_sky_net;
}

std::optional<std::string> GameDataLocator::locate(
    const std::optional<std::string>& explicit_dir,
    const std::optional<std::string>& remembered_dir,
    const std::vector<std::string>& base_dirs) {
    for (const auto& candidate : {trim_sep_opt(explicit_dir), remembered_dir}) {
        if (has_data(candidate)) {
            return candidate;
        }
    }
    for (const std::string& base0 : base_dirs) {
        const std::string base = trim_sep(base0);
        const std::string parent = retroeng::path_parent(base);
        std::vector<std::string> candidates{
            retroeng::path_join(base, "gamedata")};
        if (!parent.empty()) {
            candidates.push_back(retroeng::path_join(parent, "gamedata"));
        }
        candidates.push_back(retroeng::path_join(base, "GAMEDATA"));
        if (!parent.empty()) {
            candidates.push_back(retroeng::path_join(parent, "GAMEDATA"));
        }
        for (const std::string& candidate : candidates) {
            if (has_data(candidate)) {
                return candidate;
            }
        }
    }
    return std::nullopt;
}

std::optional<std::string> GameDataLocator::resolve_data_dir(
    std::string_view picked) {
    const std::string d = trim_sep(trim_space(picked));
    if (d.empty()) {
        return std::nullopt;
    }
    for (const char* sub :
         {"", "gamedata", "GAMEDATA", "shock/GAMEDATA", "shock/gamedata",
          "SHOCK/GAMEDATA"}) {
        const std::string candidate =
            *sub == '\0' ? d : retroeng::path_join(d, sub);
        if (has_data(candidate)) {
            return candidate;
        }
    }
    return std::nullopt;
}

std::optional<std::string> GameDataLocator::other_game_dir(
    const std::string& gamedata_dir,
    const std::optional<std::string>& remembered_other) {
    const GameKind game = game_of(gamedata_dir);
    const GameKind want = game == GameKind::SkyNet ? GameKind::FutureShock
                                                   : GameKind::SkyNet;
    if (remembered_other && game_of(*remembered_other) == want) {
        return remembered_other;
    }
    const std::string self = trim_sep(gamedata_dir);
    std::string root = retroeng::path_parent(self);
    if (root.empty()) {
        root = self;
    }

    std::vector<std::string> candidates;
    if (game == GameKind::SkyNet) {
        for (const char* sub :
             {"shock/GAMEDATA", "shock/gamedata", "SHOCK/GAMEDATA",
              "futureshock/GAMEDATA", "shock", "SHOCK"}) {
            candidates.push_back(retroeng::path_join(root, sub));
            candidates.push_back(retroeng::path_join(self, sub));
        }
    } else {
        std::string up = retroeng::path_parent(root);
        if (up.empty()) {
            up = root;
        }
        for (const char* sub :
             {"gamedata", "GAMEDATA", "skynet/gamedata", "skynet/GAMEDATA"}) {
            candidates.push_back(retroeng::path_join(up, sub));
            candidates.push_back(retroeng::path_join(root, sub));
        }
    }

    const std::string self_full = trim_sep(retroeng::full_path(self));
    for (const std::string& candidate : candidates) {
        // Godot only rules out the identical string; the full-path compare
        // also catches ".." spellings of the same folder.
        if (has_data(candidate) &&
            !same_path(retroeng::full_path(candidate), self_full)) {
            return candidate;
        }
    }
    return std::nullopt;
}

GameData::GameData(std::string dir, GameKind game,
                   std::optional<std::string> skynet_dir)
    : dir_(std::move(dir)),
      game_(game),
      variant_(game == GameKind::FutureShock ? BsaVariant::FutureShockFull
                                             : BsaVariant::SkyNetFull),
      map_archive_(GameDataLocator::map_archive_for(game)),
      skynet_dir_(game == GameKind::SkyNet
                      ? std::optional<std::string>(dir_)
                      : std::move(skynet_dir)) {}

std::optional<std::string> GameData::find(
    const std::optional<std::string>& dir, std::string_view name) const {
    if (!dir || dir->empty()) {
        return std::nullopt;
    }

    // The folder's listing, once: the upper-case DOS spelling wins, else the
    // first spelling in name order (as find_file).
    std::shared_ptr<const Listing> listing;
    {
        const std::lock_guard<std::mutex> lock(listings_mutex_);
        std::shared_ptr<const Listing>& slot = listings_[*dir];
        if (!slot) {
            auto made = std::make_shared<Listing>();
            if (retroeng::directory_exists(*dir)) {
                for (const std::string& path : retroeng::list_files(*dir)) {
                    const std::string file = retroeng::path_file_name(path);
                    const std::string key = upper(file);
                    if (file == key) {
                        (*made)[key] = path;
                        continue;
                    }
                    made->emplace(key, path);
                }
            }
            slot = std::move(made);
        }
        listing = slot;
    }

    const auto found = listing->find(upper(name));
    if (found != listing->end()) {
        return found->second;
    }
    // A folder that cannot be listed (no entries) may still open files by
    // name.
    const std::string exact = retroeng::path_join(*dir, std::string(name));
    return retroeng::file_exists(exact) ? std::optional<std::string>(exact)
                                        : std::nullopt;
}

std::unique_ptr<GameData> GameData::open(
    const std::string& dir, const std::optional<std::string>& skynet_dir) {
    const std::string trimmed = trim_sep(dir);
    const GameKind game = GameDataLocator::game_of(trimmed);
    if (game == GameKind::None) {
        return nullptr;
    }
    std::optional<std::string> sky = skynet_dir;
    if (game == GameKind::FutureShock &&
        GameDataLocator::game_of(sky) != GameKind::SkyNet) {
        sky = GameDataLocator::other_game_dir(trimmed);
    }
    return std::unique_ptr<GameData>(
        new GameData(trimmed, game, std::move(sky)));
}

std::string GameData::path_of(std::string_view name) const {
    const auto found = find(dir_, name);
    return found ? *found : retroeng::path_join(dir_, std::string(name));
}

bool GameData::exists(std::string_view name) const {
    return find(dir_, name).has_value();
}

std::unique_ptr<BsaArchive> GameData::open_archive(
    std::string_view name) const {
    return BsaArchive::open(path_of(name), variant_);
}

std::unique_ptr<BsaArchive> GameData::open_map_archive() const {
    return open_archive(map_archive_);
}

std::pair<std::string, BsaVariant> GameData::front_archive(
    std::string_view name) const {
    if (game_ == GameKind::FutureShock) {
        const auto path = find(skynet_dir_, name);
        if (path) {
            return {*path, BsaVariant::SkyNetFull};
        }
    }
    return {path_of(name), variant_};
}

std::pair<std::string, BsaVariant> GameData::hires_archive() const {
    return front_archive("MDMDHRES.BSA");
}

std::string GameData::front_path(std::string_view name) const {
    if (game_ == GameKind::FutureShock) {
        const auto path = find(skynet_dir_, name);
        if (path) {
            return *path;
        }
    }
    return path_of(name);
}

GameData::Hold::Hold(const GameData& data) : data_(data) {
    const std::lock_guard<std::mutex> lock(data_.held_mutex_);
    ++data_.holds_;
}

GameData::Hold::~Hold() {
    const std::lock_guard<std::mutex> lock(data_.held_mutex_);
    if (--data_.holds_ > 0) {
        return;
    }
    data_.held_archives_.clear();
    data_.held_bytes_.clear();
}

std::shared_ptr<BsaArchive> GameData::kept_archive(
    const std::string& path) const {
    const std::lock_guard<std::mutex> lock(held_mutex_);
    const auto found = held_archives_.find(path);
    return found != held_archives_.end() ? found->second : nullptr;
}

std::shared_ptr<const GameData::Bytes> GameData::kept_bytes(
    const std::string& key) const {
    const std::lock_guard<std::mutex> lock(held_mutex_);
    const auto found = held_bytes_.find(key);
    return found != held_bytes_.end() ? found->second : nullptr;
}

std::shared_ptr<BsaArchive> GameData::archive_at(const std::string& path,
                                                 BsaVariant key) const {
    if (std::shared_ptr<BsaArchive> kept = kept_archive(path)) {
        return kept;
    }

    // Opened outside the lock; a second thread's copy of the same archive
    // gives way to the first kept.
    std::shared_ptr<BsaArchive> opened = BsaArchive::open(path, key);
    const std::lock_guard<std::mutex> lock(held_mutex_);
    if (holds_ == 0) {
        return opened;
    }
    return held_archives_.emplace(path, std::move(opened)).first->second;
}

GameData::Bytes GameData::held(const std::string& key,
                               const std::function<Bytes()>& read) const {
    if (std::shared_ptr<const Bytes> kept = kept_bytes(key)) {
        return *kept;
    }

    Bytes bytes = read();
    const std::lock_guard<std::mutex> lock(held_mutex_);
    if (holds_ > 0) {
        held_bytes_.emplace(key, std::make_shared<const Bytes>(bytes));
    }
    return bytes;
}

std::shared_ptr<BsaArchive> GameData::shared_archive(
    std::string_view name) const {
    const auto path = find(dir_, name);
    if (!path) {
        return nullptr;
    }
    try {
        return archive_at(*path, variant_);
    } catch (const std::exception&) {
        return nullptr;
    }
}

std::optional<std::vector<std::uint8_t>> GameData::read_loose(
    std::string_view name) const {
    return held("LOOSE:" + upper(name), [this, name]() -> Bytes {
        const auto path = find(dir_, name);
        return path ? read_all(*path) : std::nullopt;
    });
}

std::optional<std::vector<std::uint8_t>> GameData::read_from_images(
    std::string_view name) const {
    const auto path =
        find(dir_, "MDMDIMGS.BSA");
    if (!path) {
        return std::nullopt;
    }
    return archive_at(*path, variant_)->read(name);
}

std::optional<std::vector<std::uint8_t>> GameData::palette_bytes() const {
    return held("PALETTE", [this]() -> Bytes {
        const auto [path, key] = front_archive("MDMDIMGS.BSA");
        if (retroeng::file_exists(path)) {
            const auto archive = archive_at(path, key);
            for (const char* name : {"SKYNET.COL", "BRIEF.COL"}) {
                auto bytes = archive->read(name);
                if (bytes && !bytes->empty()) {
                    return bytes;
                }
            }
        }
        for (const char* name : {"SHOCK.COL", "BRIEF.COL", "SKYNET.COL"}) {
            auto bytes = read_loose(name);
            if (bytes && !bytes->empty()) {
                return bytes;
            }
        }
        return std::nullopt;
    });
}

std::optional<std::vector<std::uint8_t>> GameData::col_bytes(
    std::string_view name) const {
    auto bytes = read_from_images(name);
    if (bytes && !bytes->empty()) {
        return bytes;
    }
    return read_loose(name);
}

std::optional<std::vector<std::uint8_t>> GameData::ui_palette_bytes() const {
    auto bytes = read_from_images("BRIEF.COL");
    if (bytes && !bytes->empty()) {
        return bytes;
    }
    bytes = read_loose("BRIEF.COL");
    if (bytes && !bytes->empty()) {
        return bytes;
    }
    return palette_bytes();
}

std::optional<Palette> GameData::load_palette() const {
    auto bytes = palette_bytes();
    return bytes ? Palette::parse(*bytes) : std::nullopt;
}

std::optional<HazeTable> GameData::load_haze() const {
    const auto bytes = read_loose("HAZE.000");
    if (!bytes) {
        return std::nullopt;
    }
    const auto haze = HazeTable::parse(*bytes);
    if (!haze) {
        return std::nullopt;
    }
    if (game_ != GameKind::FutureShock) {
        return haze;
    }
    const auto own = read_loose("SHOCK.COL");
    if (!own) {
        return haze;
    }
    const auto made = Palette::parse(*own);
    if (!made) {
        return haze;
    }
    const auto used = load_palette();
    if (!used) {
        return haze;
    }
    return haze->repoint(*made, *used);
}

std::optional<TextureBank> GameData::load_texture_bank(int bank) const {
    const auto bytes = read_loose("TEXTURE." + d3(bank));
    return bytes ? TextureBank::parse(*bytes) : std::nullopt;
}

std::optional<std::vector<std::uint8_t>> GameData::wld_bytes(int map) const {
    if (const auto resolver = get_wld_resolver()) {
        if (auto bytes = resolver(map)) {
            return bytes;
        }
    }
    return read_loose("WLD." + d3(map));
}

std::optional<WldTerrain> GameData::load_wld(int map) const {
    const auto bytes = wld_bytes(map);
    return bytes ? WldTerrain::parse(*bytes) : std::nullopt;
}

std::optional<MapFile> GameData::load_map(int map) const {
    auto archive = archive_at(path_of(map_archive_), variant_);
    const auto bytes = map_bytes(*archive, map);
    if (!bytes) {
        return std::nullopt;
    }
    auto parsed = MapFile::parse(*bytes);
    if (!parsed) {
        return std::nullopt;
    }
    return apply_layer(map, std::move(*parsed));
}

std::optional<std::vector<std::uint8_t>> GameData::map_bytes(
    BsaArchive& archive, int map) {
    if (auto bytes = archive.read("MAP." + d3(map))) {
        return bytes;
    }
    if (const auto resolver = get_map_resolver()) {
        return resolver(map);
    }
    return std::nullopt;
}

std::string GameData::layer_name(int map) const {
    const std::lock_guard<std::mutex> lock(layers_mutex_);
    const auto found = layers_.find(map);
    return found != layers_.end() ? found->second : "MAP." + d3(map);
}

void GameData::use_layer(int map, const std::optional<std::string>& layer) {
    const std::lock_guard<std::mutex> lock(layers_mutex_);
    if (!layer || *layer == "MAP." + d3(map)) {
        layers_.erase(map);
    } else {
        layers_[map] = *layer;
    }
}

MapFile GameData::apply_layer(int number, MapFile map) const {
    const GameData::LayerResolver resolver = get_layer_resolver();
    if (!resolver) {
        return map;
    }
    return resolver(number, layer_name(number), std::move(map));
}

std::optional<std::vector<std::uint8_t>> GameData::model_bytes(
    std::string_view file_name) const {
    return held("MODEL:" + std::string(file_name), [this, file_name]() -> Bytes {
        for (const char* archive_name : {"MDMDOBJS.BSA", "MDMDENMS.BSA"}) {
            const auto path = find(dir_, archive_name);
            if (!path) {
                continue;
            }
            auto bytes = archive_at(*path, variant_)->read(file_name);
            if (bytes && !bytes->empty()) {
                return bytes;
            }
        }
        return std::nullopt;
    });
}

std::optional<Model3D> GameData::load_model(
    std::string_view file_name) const {
    const auto bytes = model_bytes(file_name);
    return bytes ? Model3D::parse(*bytes) : std::nullopt;
}

std::optional<std::pair<WldTerrain, std::string>> GameData::load_wld_for(
    int map) const {
    if (auto own = load_wld(map)) {
        return std::make_pair(std::move(*own), d3(map));
    }
    const auto parsed = load_map(map);
    if (!parsed) {
        return std::nullopt;
    }
    const auto pairs = wld_candidates();
    std::vector<WldCandidate> candidates;
    candidates.reserve(pairs.size());
    for (const auto& [suffix, wld] : pairs) {
        candidates.push_back({suffix, &wld});
    }
    const auto fit = WldFit::best_fit(*parsed, candidates);
    if (!fit) {
        return std::nullopt;
    }
    if (auto wld = load_wld(std::stoi(fit->suffix))) {
        return std::make_pair(std::move(*wld), fit->suffix);
    }
    return std::nullopt;
}

std::vector<std::pair<std::string, WldTerrain>> GameData::wld_candidates()
    const {
    std::set<std::string> names;
    for (const std::string& path : retroeng::list_files(dir_)) {
        const std::string file = retroeng::path_file_name(path);
        if (file.size() != 7 || !starts_with_ci(file, "WLD.")) {
            continue;
        }
        const std::string suffix = file.substr(4);
        if (all_digits(suffix)) {
            names.insert(suffix);
        }
    }
    std::vector<std::pair<std::string, WldTerrain>> result;
    result.reserve(names.size());
    for (const std::string& suffix : names) {
        if (auto wld = load_wld(std::stoi(suffix))) {
            result.emplace_back(suffix, std::move(*wld));
        }
    }
    return result;
}

void GameData::set_wld_resolver(ByteResolver resolver) {
    const std::lock_guard<std::mutex> lock(resolver_mutex);
    wld_resolver_value = std::move(resolver);
}

void GameData::set_map_resolver(ByteResolver resolver) {
    const std::lock_guard<std::mutex> lock(resolver_mutex);
    map_resolver_value = std::move(resolver);
}

void GameData::set_layer_resolver(LayerResolver resolver) {
    const std::lock_guard<std::mutex> lock(resolver_mutex);
    layer_resolver_value = std::move(resolver);
}

GameData::ByteResolver GameData::wld_resolver() { return get_wld_resolver(); }

GameData::ByteResolver GameData::map_resolver() { return get_map_resolver(); }

GameData::LayerResolver GameData::layer_resolver() {
    return get_layer_resolver();
}

}  // namespace skynet::formats
