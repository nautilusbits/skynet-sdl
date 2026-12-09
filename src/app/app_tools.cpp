#include "app/app_tools.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <set>
#include <string_view>
#include <unordered_map>

#include "retroeng/core/cache_migration.h"
#include "retroeng/core/file_io.h"
#include "retroeng/core/log.h"
#include "retroeng/core/loop.h"
#include "retroeng/physics/collision_world.h"
#include "retroeng/physics/triangle_grid.h"
#include "retroeng/platform/esrgan_tool.h"
#include "retroeng/platform/png_image.h"
#include "retroeng/platform/system_dialog.h"
#include "retroeng/render/renderer.h"
#include "app/options.h"
#include "formats/bytes.h"
#include "formats/game_data.h"
#include "formats/hmi_file.h"
#include "formats/map_file.h"
#include "formats/palette.h"
#include "formats/wld_terrain.h"
#include "audio/music_tracks.h"
#include "audio/wav_writer.h"
#include "world/baking/block_store.h"
#include "gameplay/campaign/game_session.h"
#include "gameplay/campaign/play_script.h"
#include "gameplay/campaign/soldier.h"
#include "world/collision/level_collision.h"
#include "render/enhanced/irradiance_files.h"
#include "render/enhanced/irradiance_scene.h"
#include "storage/data_versions.h"
#include "world/baking/map_baker.h"
#include "gameplay/hud/hud_state.h"
#include "gameplay/hud/ui_metrics.h"
#include "settings/menu_settings.h"
#include "app/hires_job.h"
#include "assets/mods/hires_textures.h"
#include "assets/mods/material_guess.h"
#include "gameplay/player/player_controller.h"
#include "gameplay/player/player_start.h"
#include "render/weapons/laser_scope.h"
#include "gameplay/weapons/weapon_data.h"
#include "gameplay/weapons/weapon_system.h"
#include "storage/user_folder.h"

namespace skynet::app {

namespace {

using retroeng::Log;
using retroeng::Vec2;
using retroeng::Vec3;

// The console's history: logs/console-history.txt beside the settings.
constexpr const char* console_history_name = "console-history.txt";
constexpr const char* logs_name = "logs";

float seconds_since(const std::chrono::steady_clock::time_point& start) {
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - start)
        .count();
}

/// A whole number, as the tools print counts.
std::string whole(float value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.0f", value);
    return text;
}

/// One decimal ("0.0").
std::string decimal1(float value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f", value);
    return text;
}

/// The player's actions as --walk-test binds them: DOS's WASD, RUN, JUMP and
/// CROUCH on ids 0-6 (PlayerActions' defaults in the app).
player::PlayerActions walk_actions() {
    player::PlayerActions keys;
    keys.forward = 0;
    keys.back = 1;
    keys.left = 2;
    keys.right = 3;
    keys.run = 4;
    keys.jump = 5;
    keys.crouch = 6;
    return keys;
}

/// The map's entity names by file offset (a mesh's own name).
std::unordered_map<int, std::string> mesh_names(const formats::MapFile& map) {
    std::unordered_map<int, std::string> names;
    for (const formats::MapEntity& entity : map.entities()) {
        if (entity.variant() == formats::MapEntityVariant::Mesh &&
            entity.name_index >= 0 &&
            entity.name_index < static_cast<int>(map.names().size())) {
            names[entity.file_offset] =
                map.names()[static_cast<std::size_t>(entity.name_index)];
        }
    }
    return names;
}

std::string owner_name(const std::unordered_map<int, std::string>& names,
                       int owner) {
    if (owner < 0) {
        return "ground";
    }
    const auto it = names.find(owner);
    if (it == names.end()) {
        char text[32];
        std::snprintf(text, sizeof(text), "0x%X", owner);
        return text;
    }
    char text[64];
    std::snprintf(text, sizeof(text), "%s@0x%X", it->second.c_str(), owner);
    return text;
}

std::string feet_text(const Vec3& p) {
    char text[64];
    std::snprintf(text, sizeof(text), "%.1f,%.1f,%.1f", p.x, p.y, p.z);
    return text;
}

}  // namespace

bool AppTools::is_tool(const Options& options) {
    return options.bake_irradiance.has_value() ||  // G6
           options.walk_test.has_value() || options.fire_test ||
           options.music_wav.has_value() ||
           (options.play_script.has_value() && !options.screenshot);
}

bool AppTools::is_interactive(const Options& options) {
    return options.frames == std::numeric_limits<int>::max() &&
           !options.menu_script && !options.play_script;
}

bool AppTools::can_ask(const Options& options) {
    return is_interactive(options) && !options.offscreen;
}

int AppTools::fatal(const std::string& message, bool show) {
    Log::error("App", message);
    if (show) {
        retroeng::platform::SystemDialog::error("SkyNET", message);
    }
    return 1;
}

float AppTools::wrap(float degrees) {
    return std::fmod(std::fmod(degrees, 360.0f) + 360.0f, 360.0f);
}

float AppTools::console_pixel(int height) {
    // The same formula as the HUD's own (UiMetrics::console_pixel), with no
    // screen-density minimum.
    return hud::UiMetrics::console_pixel(height, 0, 0.0f);
}

retroeng::platform::DisplaySetup AppTools::display_of(
    const settings::MenuSettings& settings) {
    retroeng::platform::DisplaySetup setup;
    switch (settings.window_mode) {
        case WindowMode::Borderless:
            setup.fullscreen = retroeng::platform::Fullscreen::Desktop;
            break;
        case WindowMode::Fullscreen:
            setup.fullscreen = retroeng::platform::Fullscreen::Exclusive;
            break;
        case WindowMode::Windowed:
        default:
            setup.fullscreen = retroeng::platform::Fullscreen::Off;
            break;
    }
    setup.window = settings.window_size();
    setup.exclusive = settings.fullscreen_size();
    return setup;
}

std::string AppTools::console_history_path(const std::string& settings_path) {
    // logs/console-history.txt beside the settings (the owner keeps it, no
    // generated cache); an older build's beside the settings or in cache/
    // moves there (AppTools.cs ConsoleHistoryFile).
    const std::filesystem::path dir =
        std::filesystem::u8path(settings_path).parent_path();
    const std::filesystem::path file =
        dir / logs_name / console_history_name;
    retroeng::CacheMigration::move((dir / console_history_name).u8string(),
                                   file.u8string(),
                                   retroeng::CacheFile::personal);
    retroeng::CacheMigration::move(
        (dir / retroeng::CacheRoot::name / console_history_name).u8string(),
        file.u8string(), retroeng::CacheFile::personal);

    // The history saves into it from the first command on.
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    if (error) {
        Log::warn("App", "The console's history cannot be kept (" +
                             error.message() + ")");
    }
    return file.u8string();
}

int AppTools::bake_all(formats::GameData& data, const std::string& mods_dir,
                       bool all) {
    std::vector<formats::GameData*> sets{&data};
    std::unique_ptr<formats::GameData> other;
    if (data.game() == formats::GameKind::SkyNet) {
        if (const std::optional<std::string> dir =
                formats::GameDataLocator::other_game_dir(data.dir())) {
            other = formats::GameData::open(*dir, data.dir());
            if (other) {
                sets.push_back(other.get());
            }
        }
    }

    for (formats::GameData* set : sets) {
        baking::BlockStore store(mods_dir,
                                       storage::cache_folder(),
                                       *set);
        const auto clock = std::chrono::steady_clock::now();
        const std::vector<int> stale = store.stale(all);
        Log::info("Bake", baking::BlockStore::system_mod_name(set->game()) +
                              ": " + std::to_string(stale.size()) +
                              " map blocks to bake (checked in " +
                              whole(seconds_since(clock) * 1000.0f) + " ms)");
        int last = -1;
        store.bake(stale, [&last](int done, int total) {
            const int step = done * 10 / std::max(total, 1);
            if (step != last) {
                last = step;
                Log::info("Bake", "PREPARING GAME DATA " + std::to_string(done) +
                                      "/" + std::to_string(total));
            }
        });
        const std::vector<missions::Mission> missions =
            store.stale_missions(all);
        Log::info("Bake",
                  baking::BlockStore::system_mod_name(set->game()) +
                      ": " + std::to_string(missions.size()) +
                      " mission files to generate");
        store.bake_missions(missions);
        Log::info("Bake",
                  std::string(set->game() == formats::GameKind::SkyNet
                                  ? "SkyNet"
                                  : "Terminator: Future Shock") +
                              ": done in " +
                              whole(seconds_since(clock) * 1000.0f) + " ms");
    }

    return 0;
}

// G6: --bake-irradiance MAP|all (AppTools.BakeIrradiance).
int AppTools::bake_irradiance(formats::GameData& data,
                              const std::string& mods_dir,
                              const std::string& which) {
    using enhanced::IrradianceFiles;
    using enhanced::IrradianceScene;
    using storage::DataVersions;
    const std::vector<int> maps = which == Options::all_maps
                                      ? baking::MapBaker::map_numbers(data)
                                      : std::vector<int>{std::stoi(which)};
    const std::string cache = storage::cache_folder();
    const std::string cache_file =
        (std::filesystem::u8path(cache) / DataVersions::cache_name).u8string();
    const std::string fingerprint = DataVersions::fingerprint(
        DataVersions::check(data.dir(), data.game(), cache_file).files);
    baking::BlockStore store(mods_dir, cache, data);
    store.bake(store.stale());
    store.mount();

    static constexpr const char* preset_names[] = {"Night", "Dusk", "Interior"};
    int failed = 0;
    for (const int number : maps) {
        const auto clock = std::chrono::steady_clock::now();
        char name[16];
        std::snprintf(name, sizeof(name), "MAP.%03d", number);
        const std::optional<formats::MapFile> map = data.load_map(number);
        std::shared_ptr<const baking::MapBlock> block =
            map ? store.load(number) : nullptr;
        if (map && !block) {
            if (std::optional<baking::MapBlock> baked =
                    baking::MapBaker::bake(data, number)) {
                block = std::make_shared<const baking::MapBlock>(
                    std::move(*baked));
            }
        }
        const std::optional<enhanced::IrradianceInput> input =
            block ? IrradianceScene::build(data, *block, *map, number)
                  : std::nullopt;
        if (!input) {
            Log::warn("Bake", std::string(name) +
                                  ": no map, block or triangles; skipped");
            failed++;
            continue;
        }

        const float prepared = seconds_since(clock);
        const retroeng::render::IrradianceVolume volume =
            retroeng::render::irradiance_bake::bake(input->meshes, input->lamps,
                                                    input->settings);
        const float baked = seconds_since(clock) - prepared;
        const std::string key = IrradianceFiles::key_of(
            fingerprint, IrradianceFiles::map_hash_of(*block));
        const std::string file =
            IrradianceFiles::path_of(cache, data.game(), key, number);
        if (!IrradianceFiles::write(volume, file)) {
            failed++;
            continue;
        }

        char line[256];
        std::snprintf(line, sizeof(line),
                      "%s %s: %d triangles, %zu lamps; %dx%dx%d probes every "
                      "%.0f u; input %.1f s, bake %.1f s",
                      name, preset_names[static_cast<int>(input->preset)],
                      input->triangles, input->lamps.size(), volume.size_x(),
                      volume.size_y(), volume.size_z(), volume.spacing(),
                      prepared, baked);
        std::error_code error;
        const std::uintmax_t size = std::filesystem::file_size(
            std::filesystem::u8path(file), error);
        Log::info("Bake", std::string(line) + "; " +
                              std::to_string(error ? 0 : size / 1024) + " KB " +
                              std::filesystem::u8path(file)
                                  .lexically_relative(std::filesystem::u8path(
                                      storage::user_folder()))
                                  .u8string());
    }

    return failed == static_cast<int>(maps.size()) ? 1 : 0;
}

int AppTools::gen_hires(formats::GameData& data, const std::string& mods_dir,
                        const std::string& cache_dir,
                        const std::optional<std::string>& banks) {
    // --banks 210, 214: the TEXTURE banks to do alone (an empty list does
    // none, as in the C# tool).
    std::optional<std::set<int>> only;
    if (banks) {
        only.emplace();
        std::string_view text = *banks;
        while (!text.empty()) {
            const std::size_t comma = text.find(',');
            const std::string_view part =
                comma == std::string_view::npos ? text : text.substr(0, comma);
            const std::size_t first = part.find_first_not_of(" \t");
            const std::size_t last = part.find_last_not_of(" \t");
            if (first != std::string_view::npos) {
                only->insert(std::stoi(
                    std::string(part.substr(first, last - first + 1))));
            }
            text = comma == std::string_view::npos
                       ? std::string_view()
                       : text.substr(comma + 1);
        }
    }

    // The job borrows the data; wait() below keeps it alive for the whole run.
    const std::shared_ptr<formats::GameData> shared =
        std::shared_ptr<formats::GameData>(&data,
                                           [](formats::GameData*) {});
    const std::unique_ptr<app::HiresJob> job =
        app::HiresJob::start(shared, retroeng::full_path(mods_dir),
                                    cache_dir,
                                    retroeng::platform::EsrganTool::release(),
                                    std::move(only));
    job->wait();
    std::printf("%s\n", job->status().c_str());
    return job->state() == menu::MenuJobState::Done ? 0 : 1;
}

int AppTools::gen_relief(formats::GameData& data,
                         const std::string& mod_dir) {
    return mods::HiresTextures::generate_relief(
               data, retroeng::full_path(mod_dir),
               [](const std::vector<std::uint8_t>& png) {
                   return retroeng::platform::decode_png(png);
               }) > 0
               ? 0
               : 1;
}

int AppTools::gen_materials(formats::GameData& data,
                            const std::string& file) {
    const mods::MaterialTable table = mods::MaterialGuess::generate(
        data, [](const std::string& line) { std::printf("%s\n", line.c_str()); });
    const std::vector<std::uint8_t> json = table.to_json(
        "Made by SkyNet --gen-materials (MaterialGuess), then picked by hand; "
        "docs/modding.md, Materials.");
    retroeng::FileWriter writer(retroeng::full_path(file));
    if (!json.empty()) {
        writer.write(json.data(), json.size());
    }
    writer.close();
    return 0;
}

int AppTools::play_headless(formats::GameData& data, const std::string& path,
                            enemies::DifficultyLevel difficulty) {
    const auto clock = std::chrono::steady_clock::now();
    campaign::GameSession session(data);
    session.logger = [](const std::string& line) { Log::info("Session", line); };
    session.set_difficulty(enemies::Difficulty::of(difficulty));
    const campaign::PlayScript script =
        campaign::PlayScript::load(path);
    const std::vector<std::string> failures =
        script.run(session, [](const std::string& line) {
            Log::info("Script", line);
        });
    Log::info(
        "Script",
        "Script " + std::filesystem::u8path(path).filename().u8string() + ": " +
            (failures.empty() ? "every check held"
                              : std::to_string(failures.size()) + " failed") +
            "; " + std::to_string(session.maps_entered()) + " maps entered, " +
            (session.mission()
                 ? "mission " + std::to_string(session.mission()->number)
                 : std::string("mission -")) +
            " on MAP." + [&] {
                char map[16];
                std::snprintf(map, sizeof(map), "%03d", session.map_number());
                return std::string(map);
            }() +
            ", " + whole(seconds_since(clock) * 1000.0f) + " ms");
    for (const std::string& failure : failures) {
        Log::info("Script", "  " + failure);
    }

    return failures.empty() ? 0 : 1;
}

void AppTools::spawn_player(player::PlayerController& player,
                            retroeng::physics::CollisionWorld& world,
                            const formats::MapFile& map,
                            const formats::WldTerrain* wld,
                            const Options& options) {
    const PlayerStartPosition start = PlayerStart::find(map, wld);
    if (!start.found) {
        Log::info("App", "No player-start marker: starting above the middle of "
                         "the map.");
    }

    Vec3 feet = start.feet;
    if (options.position) {
        feet = *options.position -
               Vec3{0.0f, player::PlayerController::eye_height, 0.0f};
    } else {
        feet = PlayerStart::clear(world, player.body(), feet);
    }

    const float yaw =
        options.yaw ? *options.yaw * 3.14159265358979323846f / 180.0f
                    : start.yaw;
    player.spawn(feet, yaw);
    player.pitch =
        (options.pitch ? *options.pitch : 0.0f) *
        3.14159265358979323846f / 180.0f;
    player.noclip = options.position.has_value() && !options.walk_test;
}

int AppTools::walk_test(formats::GameData& data, const Options& options,
                        int ticks) {
    const auto clock = std::chrono::steady_clock::now();
    const int number = options.map_or_default();
    std::optional<LevelCollisionLoad> load =
        LevelCollision::load(data, number);
    if (!load) {
        char text[96];
        std::snprintf(text, sizeof(text),
                      "MAP.%03d is not in the data or does not parse.", number);
        Log::error("WalkTest", text);
        return 1;
    }

    const formats::WldTerrain* wld =
        load->wld ? &*load->wld : nullptr;
    char header[192];
    std::snprintf(header, sizeof(header),
                  "MAP.%03d: %s; collision %d meshes, %d triangles%s, built in "
                  "%.0f ms",
                  number, load->map.is_outdoor() ? "outdoor" : "indoor",
                  load->collision.stats.meshes,
                  load->collision.stats.triangles, wld ? " + the ground" : "",
                  seconds_since(clock) * 1000.0f);
    Log::info("WalkTest", header);
    if (!load->collision.stats.missing.empty()) {
        std::string missing = "Missing: ";
        for (std::size_t i = 0; i < load->collision.stats.missing.size(); ++i) {
            if (i != 0) {
                missing += ", ";
            }
            missing += load->collision.stats.missing[i];
        }
        Log::info("WalkTest", missing);
    }

    player::PlayerController player(*load->collision.world);
    spawn_player(player, *load->collision.world, load->map, wld, options);
    const player::PlayerActions keys = walk_actions();
    std::uint64_t held = retroeng::TickInput::bit(keys.forward);
    if (options.walk_run) {
        held |= retroeng::TickInput::bit(keys.run);
    }
    retroeng::TickInput input;
    input.down = held;

    const std::unordered_map<int, std::string> names = mesh_names(load->map);
    const auto owner = [&names](int value) { return owner_name(names, value); };

    char line[192];
    std::snprintf(line, sizeof(line), "start %s yaw %.0f",
                  feet_text(player.position).c_str(),
                  player.yaw * 180.0f / 3.14159265358979323846f);
    Log::info("WalkTest", line);
    for (int i = 0; i < ticks_per_second / 2; ++i) {
        player.step(retroeng::TickInput{}, 1.0f / ticks_per_second, keys);
    }

    std::snprintf(line, sizeof(line), "settled %s floor %s",
                  feet_text(player.position).c_str(),
                  player.on_floor() ? "yes" : "no");
    Log::info("WalkTest", line);

    const auto timer = std::chrono::steady_clock::now();
    Vec3 last = player.position;
    for (int tick = 1; tick <= ticks; ++tick) {
        if (options.walk_to) {
            const Vec2 to{options.walk_to->x - player.position.x,
                          options.walk_to->y - player.position.z};
            if (to.length() < 20.0f) {
                std::snprintf(line, sizeof(line),
                              "t %.2f s reached the target",
                              tick / static_cast<float>(ticks_per_second));
                Log::info("WalkTest", line);
                break;
            }
            player.yaw = std::atan2(-to.x, -to.y);
        }

        player.step(input, 1.0f / ticks_per_second, keys);
        if (tick % std::max(options.walk_every, 1) == 0 || tick == ticks) {
            const Vec3 moved = player.position - last;
            last = player.position;
            const Vec2 speed{player.velocity.x, player.velocity.z};
            std::snprintf(
                line, sizeof(line),
                "t %.2f s feet %s speed %.0f moved %.1f floor %s wall %s",
                tick / static_cast<float>(ticks_per_second),
                feet_text(player.position).c_str(), speed.length(),
                Vec2{moved.x, moved.z}.length(),
                player.on_floor() ? owner(player.floor_owner()).c_str() : "-",
                player.on_wall() ? owner(player.wall_owner()).c_str() : "-");
            Log::info("WalkTest", line);
        }
    }

    std::snprintf(line, sizeof(line),
                  "%d ticks in %.0f ms; fall damage %.0f", ticks,
                  seconds_since(timer) * 1000.0f, player.fall_damage);
    Log::info("WalkTest", line);
    return 0;
}

std::vector<std::uint8_t> AppTools::scope_ramp(
    const formats::Palette& palette) {
    constexpr int rgba = 4;
    constexpr int six_bit_shift = 2;
    constexpr std::uint8_t opaque = 255;

    // A grey palette (each index's 6-bit brightness i / 4) through the green
    // table gives each average byte its green index.
    std::vector<std::uint8_t> grey(formats::Palette::raw_size);
    for (int i = 0; i < formats::Palette::colors; ++i) {
        const auto light = static_cast<std::uint8_t>(i >> six_bit_shift);
        std::fill_n(grey.begin() + i * 3, 3, light);
    }

    const std::optional<formats::Palette> grey_palette =
        formats::Palette::parse(grey);
    std::vector<std::uint8_t> ramp(
        static_cast<std::size_t>(formats::Palette::colors) * rgba);
    if (!grey_palette) {
        return ramp;
    }

    // Each green index's colour in the game's palette.
    const std::array<std::uint8_t, 256> green =
        weapons::LaserScope::remap(*grey_palette);
    for (int i = 0; i < formats::Palette::colors; ++i) {
        const int index = green[static_cast<std::size_t>(i)];
        const std::size_t at = static_cast<std::size_t>(i) * rgba;
        ramp[at] = palette.r(index);
        ramp[at + 1] = palette.g(index);
        ramp[at + 2] = palette.b(index);
        ramp[at + 3] = opaque;
    }
    return ramp;
}

int AppTools::north_offset(const formats::MapFile& map) {
    for (const formats::MapEntity& entity : map.entities()) {
        if (entity.variant() == formats::MapEntityVariant::Sprite &&
            entity.is_marker() && entity.marker_type == 7) {
            return ((entity.param16 % 360) + 360) % 360;
        }
    }
    return 0;
}

std::string AppTools::describe(const weapons::ShotReport& report) {
    const auto& names = weapons::WeaponTable::names();
    const char* what =
        report.weapon >= 0 && report.weapon < static_cast<int>(names.size())
            ? names[static_cast<std::size_t>(report.weapon)]
            : "-";
    std::string text = std::string(what) + ": " + report.what + " at " +
                       decimal1(report.point.x) + "," +
                       decimal1(report.point.y) + "," +
                       decimal1(report.point.z);
    if (report.owner >= 0) {
        char owner[32];
        std::snprintf(owner, sizeof(owner), " owner 0x%X", report.owner);
        text += owner;
    } else if (report.target == nullptr) {
        text += " ground/geometry";
    }
    if (report.points > 0.0f) {
        char points[48];
        std::snprintf(points, sizeof(points), " %.1f points", report.points);
        text += points;
    }
    return text;
}

int AppTools::music_wav(formats::GameData& data, const Options& options,
                        const std::string& path, double seconds) {
    const std::optional<formats::MapFile> map =
        data.load_map(options.map_or_default());
    const std::string name =
        map ? std::string(audio::MusicTracks::for_map(*map))
            : std::string(audio::MusicTracks::for_map_type(0));
    const std::optional<std::vector<std::uint8_t>> bytes =
        data.read_loose(name);
    if (!bytes) {
        Log::error("Music", name + " is not in the data or does not parse.");
        return 1;
    }
    const std::optional<formats::HmiFile> song = formats::HmiFile::parse(
        formats::ByteSpan{bytes->data(), bytes->size()});
    if (!song) {
        Log::error("Music", name + " is not in the data or does not parse.");
        return 1;
    }

    const auto clock = std::chrono::steady_clock::now();
    const std::vector<std::uint8_t> wav =
        audio::WavWriter::render_song(*song, seconds);
    std::ofstream file(std::filesystem::u8path(path), std::ios::binary);
    if (!file) {
        Log::error("Music", "cannot write " + path);
        return 1;
    }
    file.write(reinterpret_cast<const char*>(wav.data()),
               static_cast<std::streamsize>(wav.size()));
    if (!file) {
        Log::error("Music", "cannot write " + path);
        return 1;
    }

    char text[192];
    std::snprintf(text, sizeof(text),
                  "MAP.%03d: %s, %.1f s rendered in %.0f ms to %s",
                  options.map_or_default(), name.c_str(), seconds,
                  seconds_since(clock) * 1000.0f, path.c_str());
    Log::info("Music", text);
    return 0;
}

int AppTools::fire_test(formats::GameData& data, const Options& options) {
    const int number = options.map_or_default();
    std::optional<LevelCollisionLoad> load =
        LevelCollision::load(data, number);
    if (!load) {
        char text[96];
        std::snprintf(text, sizeof(text),
                      "MAP.%03d is not in the data or does not parse.", number);
        Log::error("FireTest", text);
        return 1;
    }

    const formats::WldTerrain* wld = load->wld ? &*load->wld : nullptr;
    player::PlayerController player(*load->collision.world);
    spawn_player(player, *load->collision.world, load->map, wld, options);
    const player::PlayerActions keys = walk_actions();
    for (int i = 0; i < ticks_per_second / 2; ++i) {
        player.step(retroeng::TickInput{}, 1.0f / ticks_per_second, keys);
    }

    const weapons::WeaponTable table =
        weapons::WeaponTable::load(data);
    SoldierTarget soldier(player);
    weapons::WeaponSystem weapons(table, *load->collision.world);
    weapons.player = &soldier;

    // Without --yaw, aim at the nearest placed mesh in plain sight and stand a
    // test target on it (a prop the behaviour layer will register the same way,
    // by its collision owner).
    std::unique_ptr<TestTarget> prop;
    if (!options.yaw) {
        const std::optional<NearestMesh> nearest =
            nearest_mesh(*load->collision.world, player.eye_position());
        if (nearest) {
            const Vec3 to = nearest->point - player.eye_position();
            player.yaw = std::atan2(-to.x, -to.z);
            player.pitch = std::asin(std::clamp(
                to.y / std::max(to.length(), 1e-6f), -1.0f, 1.0f));
            prop = std::make_unique<TestTarget>(
                nearest->name ? nearest->name(load->map) : std::string("mesh"),
                nearest->point, 0.0f);
            weapons.targets().register_owner(nearest->owner, prop.get());
            char text[192];
            std::snprintf(text, sizeof(text),
                          "Target: %s, %.0f units away at %.0f,%.0f,%.0f",
                          prop->name().c_str(), to.length(), nearest->point.x,
                          nearest->point.y, nearest->point.z);
            Log::info("FireTest", text);
        }
    }

    int ticks = 0;
    weapons.reported = [&ticks](const weapons::ShotReport& report) {
        char text[32];
        std::snprintf(text, sizeof(text), "  t %.2f s ",
                      ticks / static_cast<float>(ticks_per_second));
        Log::info("FireTest", std::string(text) + describe(report));
    };

    char header[192];
    std::snprintf(
        header, sizeof(header),
        "MAP.%03d: table %s; eye %.0f,%.0f,%.0f yaw %.0f pitch %.0f", number,
        table.source.c_str(), player.eye_position().x, player.eye_position().y,
        player.eye_position().z,
        player.yaw * 180.0f / 3.14159265358979323846f,
        player.pitch * 180.0f / 3.14159265358979323846f);
    Log::info("FireTest", header);

    const float dt = 1.0f / ticks_per_second;
    const auto run = [&](const char* label, int seconds,
                         const std::function<weapons::WeaponInput(int)>&
                             input) {
        Log::info("FireTest", label);
        for (int t = 0; t < seconds * ticks_per_second; ++t, ++ticks) {
            const weapons::Shooter shooter{player.eye_position(),
                                                 player.yaw, player.pitch,
                                                 player.velocity};
            weapons.tick(input(t), shooter, dt);
        }
    };

    weapons.inventory().add_ammo(3, 5);
    weapons.inventory().grant(6);
    run("UZI, trigger held 1 s:", 1, [](int t) {
        weapons::WeaponInput input;
        input.fire = true;
        input.select = t == 0 ? 1 : -1;
        return input;
    });
    Log::info("FireTest", "  bullets left " +
                              std::to_string(weapons.inventory().pool(0)));
    run("PIPE, one swing:", 1, [](int t) {
        weapons::WeaponInput input;
        input.fire = t == 15;
        input.select = t == 0 ? 0 : -1;
        return input;
    });
    run("PIPE BOMB, one throw:", 4, [](int t) {
        weapons::WeaponInput input;
        input.throw_item = t == 0;
        input.select_thrown = t == 0 ? 14 : -1;
        return input;
    });
    Log::info("FireTest", "  pipe bombs left " +
                              std::to_string(weapons.inventory().pool(5)));
    run("ROCKET LAUNCHER, one shot:", 4, [](int t) {
        weapons::WeaponInput input;
        input.fire = t == 15;
        input.select = t == 0 ? 6 : -1;
        return input;
    });

    Log::info("FireTest", "soldier took " + decimal1(soldier.taken()) +
                              " points");
    if (prop) {
        Log::info("FireTest", prop->name() + " took " +
                                  decimal1(prop->taken()) + " points in " +
                                  std::to_string(prop->hits()) + " hits");
    }
    return 0;
}

std::optional<NearestMesh> AppTools::nearest_mesh(
    retroeng::physics::CollisionWorld& world, const Vec3& eye) {
    std::optional<NearestMesh> best;
    float best_distance = 1500.0f;
    for (retroeng::physics::TriangleSource* source : world.sources()) {
        auto* grid = dynamic_cast<retroeng::physics::TriangleGrid*>(source);
        if (grid == nullptr) {
            continue;
        }
        for (const retroeng::physics::Triangle& tri : grid->triangles()) {
            const Vec3 centre = (tri.a + tri.b + tri.c) / 3.0f;
            const Vec3 to = centre - eye;
            const float distance = to.length();
            if (tri.owner < 0 || distance >= best_distance || distance < 100.0f ||
                std::fabs(to.y) > distance * 0.5f) {
                continue;
            }

            retroeng::physics::Hit hit;
            if (world.raycast(eye, to / distance, distance + 1.0f, hit) &&
                hit.owner == tri.owner) {
                const int owner = tri.owner;
                best_distance = distance;
                NearestMesh found;
                found.owner = owner;
                found.point = hit.point;
                found.name = [owner](const formats::MapFile& map) {
                    for (const formats::MapEntity& entity : map.entities()) {
                        if (entity.file_offset == owner &&
                            entity.name_index >= 0 &&
                            entity.name_index <
                                static_cast<int>(map.names().size())) {
                            return map.names()[static_cast<std::size_t>(
                                entity.name_index)];
                        }
                    }
                    return std::string("mesh");
                };
                best = std::move(found);
            }
        }
    }
    return best;
}

float SoldierTarget::health() const noexcept {
    return std::max(0.0f, static_cast<float>(hud::HudRecords::soldier_health) -
                              taken_);
}

Vec3 SoldierTarget::centre() const {
    return player_.position +
           Vec3{0.0f, player::PlayerController::body_height / 2.0f, 0.0f};
}

void SoldierTarget::take_damage(const Damage& damage) {
    taken_ += damage.points;
    char text[64];
    std::snprintf(text, sizeof(text), "Soldier: %.1f points", damage.points);
    Log::info("FireTest", text);
}

void TestTarget::take_damage(const Damage& damage) {
    taken_ += damage.points;
    ++hits_;
}

}  // namespace skynet::app
