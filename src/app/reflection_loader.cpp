#include "app/reflection_loader.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <mutex>
#include <system_error>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/render/projection.h"

#include "app/app_format.h"
#include "app/data_check.h"
#include "app/loading_screen.h"
#include "formats/game_data.h"
#include "render/enhanced/look_lighting.h"
#include "render/enhanced/reflection_files.h"
#include "render/enhanced/reflection_placement.h"
#include "render/scene_depth.h"
#include "settings/menu_settings.h"
#include "storage/user_folder.h"

namespace skynet::app {

namespace {

namespace fs = std::filesystem;
using enhanced::ReflectionFiles;
using enhanced::ReflectionPlacement;
using retroeng::Log;
using retroeng::Mat4;
using retroeng::Vec3;
using retroeng::render::ProbeCapture;
using retroeng::render::ReflectionProbe;
using retroeng::render::Reflections;

constexpr const char* render_log = "Render";
/// How long a load waits for main to draw one capture frame (done never fires
/// on an unlit frame).
constexpr std::chrono::seconds probe_wait{5};
constexpr float half_pi = 1.57079632679489661923f;
/// The capture frame's own view (AppHost.cs's camera).
constexpr float field_of_view = 70.0f * 3.14159265358979323846f / 180.0f;
constexpr float near_plane = SceneDepth::near_plane;
constexpr float far_plane = SceneDepth::far_plane;
/// The capture's loading frame: the load's stage before the game shows.
constexpr float capture_bar = 5.0f / 6.0f;
constexpr int bytes_per_kb = 1024;

const char* detail_name(Detail detail) {
    switch (detail) {
    case Detail::Low:
        return "Low";
    case Detail::Medium:
        return "Medium";
    case Detail::High:
        break;
    }
    return "High";
}

const char* shadows_name(retroeng::render::ShadowQuality shadows) {
    switch (shadows) {
    case retroeng::render::ShadowQuality::Off:
        return "Off";
    case retroeng::render::ShadowQuality::Low:
        return "Low";
    case retroeng::render::ShadowQuality::High:
        break;
    }
    return "High";
}

/// A capture's probe, handed over from the thread that runs done.
struct ProbeSlot {
    std::mutex mutex;
    std::condition_variable shown;
    std::shared_ptr<const ReflectionProbe> probe;
    bool done = false;
};

}  // namespace

std::optional<retroeng::render::ShadowQuality> ReflectionLoader::load(
    Level& map, const ProbeScene& scene) {
    map.set_reflection_probes(nullptr);
    if (!scene.renderer.lighting()) {
        return std::nullopt;
    }

    const std::chrono::steady_clock::time_point clock =
        std::chrono::steady_clock::now();
    const std::optional<std::string> file = file_of(map.number(), scene);
    std::optional<Reflections::Probes> probes =
        file ? ReflectionFiles::read(*file) : std::nullopt;
    const bool read = probes.has_value();
    if (!probes) {
        probes = capture(map, scene);
    }
    if (!probes) {
        Log::info(render_log, "Reflections on " + map_name(map.number()) + ": none");
        return std::nullopt;
    }

    const double captured = ms_since(clock);
    if (!read && file) {
        ReflectionFiles::write(*file, *probes);
    }

    std::error_code error;
    const std::uintmax_t size =
        file ? fs::file_size(fs::u8path(*file), error) / bytes_per_kb : 0;
    char ms[32];
    std::snprintf(ms, sizeof(ms), "%.0f", captured);
    Log::info(render_log,
              "Reflections on " + map_name(map.number()) + ": " +
                  std::to_string(probes->size()) + " probes " +
                  (read ? "read" : "captured") + " in " + ms + " ms, " +
                  std::to_string(error ? 0 : size) + " KB (" +
                  (file ? fs::u8path(*file).filename().u8string() : "not cached") +
                  ")");
    map.set_reflection_probes(
        std::make_shared<const Reflections::Probes>(std::move(*probes)));
    const retroeng::render::Lighting lit =
        enhanced::LookLighting::for_level(map, scene.settings);
    scene.renderer.set_lighting(lit);
    return lit.shadow_quality;
}

std::optional<std::string> ReflectionLoader::file_of(
    int map, const ProbeScene& scene) {
    const std::string* print = print_.of(scene.data);
    if (print == nullptr) {
        return std::nullopt;
    }

    const std::string look = ReflectionFiles::look_of(
        scene.mods, detail_name(scene.settings.detail), scene.settings.ambient,
        shadows_name(scene.settings.shadows));
    return ReflectionFiles::path_of(storage::cache_folder(),
                                    scene.data.game(), *print, look, map);
}

std::optional<Reflections::Probes> ReflectionLoader::capture(
    Level& map, const ProbeScene& scene) {
    const std::vector<ProbeCapture> places = ReflectionPlacement::of(
        map.block(),
        map.outdoor() ? enhanced::ProbeSite::Outdoor
                      : enhanced::ProbeSite::Interior,
        map.far());
    if (places.empty()) {
        return std::nullopt;
    }

    // A split loop's load only publishes the frame: main draws it later and
    // runs done there (issue #37). Wait for it, so the next capture does not
    // reuse frame_ too early. Shared: a late done after a timeout still
    // sets its slot.
    std::vector<std::shared_ptr<ProbeSlot>> slots;
    for (const ProbeCapture& place : places) {
        auto slot = std::make_shared<ProbeSlot>();
        slots.push_back(slot);
        probe_frame(map, scene, place,
                    [slot](std::shared_ptr<const ReflectionProbe> probe) {
            {
                std::lock_guard<std::mutex> lock(slot->mutex);
                slot->probe = std::move(probe);
                slot->done = true;
            }
            slot->shown.notify_all();
        });

        std::unique_lock<std::mutex> lock(slot->mutex);
        if (!slot->shown.wait_for(lock, probe_wait, [&slot] { return slot->done; })) {
            break;
        }
    }

    Reflections::Probes probes;
    for (const std::shared_ptr<ProbeSlot>& slot : slots) {
        std::lock_guard<std::mutex> lock(slot->mutex);
        if (slot->probe) {
            probes.push_back(slot->probe);
        }
    }
    if (probes.size() != places.size()) {
        Log::warn(render_log, "Reflections on " + map_name(map.number()) + ": " +
                                  std::to_string(places.size() - probes.size()) +
                                  " of " + std::to_string(places.size()) +
                                  " captures did not come back");
        return std::nullopt;
    }
    return probes;
}

void ReflectionLoader::probe_frame(Level& map, const ProbeScene& scene,
                                   const ProbeCapture& place,
                                   retroeng::render::ProbeDone done) {
    const Vec3 eye = place.position;
    map.capture(map.as_loaded(), frame_);
    map.draw(frame_, eye, half_pi / static_cast<float>(place.size));

    lights_.clear();
    scene.effects.collect(lights_, map, scene.data, 0.0f, eye,
                          scene.renderer.lighting()->shadow_quality,
                          scene.play, scene.behaviour, scene.weapons);
    scene.effects.apply(scene.renderer, lights_, eye, map.far(),
                        map.light_budget);

    // The frame's own view: along +z from the probe (its shadows and lamps'
    // grid are fitted to it).
    const float aspect = scene.renderer.aspect_ratio();
    const Mat4 view = Mat4::create_look_at(eye, eye + Vec3::unit_z(), Vec3::unit_y());
    const Mat4 projection =
        retroeng::render::projection::reversed_infinite(field_of_view, aspect, near_plane);
    Mat4 rotation = view;
    rotation.m[12] = 0.0f;
    rotation.m[13] = 0.0f;
    rotation.m[14] = 0.0f;
    Mat4 clip_to_direction;
    if (!(rotation * projection).try_invert(clip_to_direction)) {
        clip_to_direction = Mat4::zero();
    }
    retroeng::render::View frame(view * projection, clip_to_direction, eye);
    frame.lens = retroeng::render::Lens{view, field_of_view, aspect, near_plane, far_plane};
    scene.renderer.set_reversed_z(true);

    loading_.paint("PREPARING THE MAP...", capture_bar);
    scene.renderer.capture_probe(place, std::move(done));
    scene.renderer.present(frame, map.sky_colour());
}

}  // namespace skynet::app
