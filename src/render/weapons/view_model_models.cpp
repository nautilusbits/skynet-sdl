#include "render/weapons/view_model_models.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <string>

#include "retroeng/core/gltf.h"
#include "retroeng/core/json.h"
#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"
#include "assets/mods/materials.h"
#include "assets/mods/mod_content.h"
#include "gameplay/weapons/weapon_data.h"

namespace skynet::weapons {
namespace {

using retroeng::JsonItem;
using retroeng::Vec3;

float number(const JsonItem& item) {
    const float value = static_cast<float>(item.as_double());
    if (!std::isfinite(value)) {
        throw std::runtime_error("a number must be finite");
    }
    return value;
}

Vec3 vector_of(const JsonItem& item) {
    std::vector<float> values = item.to_array(number);
    if (values.size() != 3) {
        throw std::runtime_error("a vector needs 3 numbers");
    }
    return Vec3{values[0], values[1], values[2]};
}

}  // namespace

Vec3 ViewModelSidecar::offset_for(float aspect) const {
    if (!offset_wide.has_value()) {
        return offset;
    }

    const float t = std::clamp((aspect - narrow_aspect) / (wide_aspect - narrow_aspect),
                               0.0f, 1.0f);
    if (t <= 0.0f) {
        return offset;
    }
    if (t >= 1.0f) {
        return *offset_wide;
    }
    return offset + (*offset_wide - offset) * t;
}

ViewModelSidecar ViewModelSidecar::defaults() { return ViewModelSidecar{}; }

ViewModelSidecar ViewModelSidecar::parse(std::string_view json) {
    ViewModelSidecar sidecar = defaults();
    try {
        const JsonItem root = JsonItem::parse(json, true).as_object();
        for (const retroeng::JsonMember& member : root.members()) {
            const std::string& key = member.first;
            const JsonItem& value = *member.second;
            if (key == "offset") {
                sidecar.offset = vector_of(value);
            } else if (key == "scale") {
                sidecar.scale = number(value);
            } else if (key == "rotation") {
                sidecar.rotation = vector_of(value);
            } else if (key == "recoilBack") {
                sidecar.recoil_back = number(value);
            } else if (key == "recoilPitch") {
                sidecar.recoil_pitch = number(value);
            } else if (key == "swing") {
                sidecar.swing = number(value);
            } else if (key == "sway") {
                sidecar.sway = number(value);
            } else if (key == "offsetWide") {
                sidecar.offset_wide = vector_of(value);
            } else if (key == "pivot") {
                sidecar.pivot = vector_of(value);
            } else if (key == "muzzle") {
                sidecar.muzzle = vector_of(value);
            } else if (key == "flashSize") {
                sidecar.flash_size = number(value);
            } else if (key == "minLight") {
                sidecar.min_light = number(value);
            } else if (key == "comment" || key == "source" ||
                       key == "licence" || key == "license") {
                continue;
            } else {
                throw std::runtime_error("unknown key '" + key + "'");
            }
        }
    } catch (const retroeng::JsonDataException& e) {
        throw std::runtime_error(e.what());
    }

    if (sidecar.scale < 0.0f || sidecar.sway < 0.0f ||
        sidecar.flash_size < 0.0f) {
        throw std::runtime_error("scale, sway and flashSize must not be negative");
    }
    if (sidecar.min_light < 0.0f || sidecar.min_light > 1.0f) {
        throw std::runtime_error("minLight must be 0 to 1");
    }
    return sidecar;
}

std::optional<std::string> ViewModelModels::file_name(int record) {
    if (record < 0 ||
        record >= weapons::WeaponTable::motion_detector) {
        return std::nullopt;
    }

    std::string name =
        weapons::WeaponTable::names()[static_cast<std::size_t>(record)];
    for (char& c : name) {
        if (c == ' ') {
            c = '_';
        }
    }
    return name;
}

std::shared_ptr<const ViewModelModel> ViewModelModels::drawn(int record,
                                                             bool enhanced) {
    if (!enhanced) {
        return nullptr;
    }
    const std::optional<std::string> name = file_name(record);
    if (!name.has_value()) {
        return nullptr;
    }

    const std::shared_ptr<retroeng::VirtualFileSystem> files = mods::ModContent::files();
    static std::mutex gate;
    static std::shared_ptr<Loaded> loaded;

    const std::lock_guard lock(gate);
    if (!loaded || loaded->files != files) {
        loaded = std::make_shared<Loaded>();
        loaded->files = files;
        const std::size_t count =
            static_cast<std::size_t>(weapons::WeaponTable::motion_detector);
        loaded->models.resize(count);
        loaded->read.assign(count, false);
    }

    const std::size_t index = static_cast<std::size_t>(record);
    if (!loaded->read[index]) {
        loaded->models[index] =
            files != nullptr && mods::ModContent::has_models()
                ? read(*files, record, *name)
                : nullptr;
        loaded->read[index] = true;
    }

    return loaded->models[index];
}

std::shared_ptr<const ViewModelModel> ViewModelModels::read(
    retroeng::VirtualFileSystem& files, int record, const std::string& name) {
    ViewModelSidecar sidecar;
    try {
        if (std::optional<std::vector<std::uint8_t>> json =
                files.try_read_all_bytes(folder + name + ".json")) {
            sidecar = ViewModelSidecar::parse(std::string_view(
                reinterpret_cast<const char*>(json->data()), json->size()));
        }
    } catch (const std::exception& e) {
        retroeng::Log::warn("Mods", std::string(folder) + name + ".json: " +
                                        e.what() + "; the DOS art stays");
        return nullptr;
    }

    // The prop sidecar is not read (ours above): the model in its own space.
    std::shared_ptr<mods::ModelReplacement> loaded = mods::ModelReplacement::load(
        files, std::string("viewmodels/") + name, mods::ModelSidecar::defaults());
    if (!loaded) {
        return nullptr;
    }

    // The light floor in the surfaces' emission (the gun reads on a night map
    // as the DOS art does).
    if (sidecar.min_light > 0.0f) {
        for (mods::ReplacementSurface& surface : loaded->surfaces) {
            surface = surface.with_light_floor(sidecar.min_light);
        }
    }

    const auto [box_min, box_max] = loaded->model.bounds();
    if (loaded->model.triangles() <= 0) {
        retroeng::Log::warn("Mods", std::string(folder) + name +
                                        ": no vertices; the DOS art stays");
        return nullptr;
    }

    auto model = std::make_shared<ViewModelModel>();
    model->record = record;
    model->model = std::move(loaded);
    model->sidecar = sidecar;
    model->box_min = box_min;
    model->box_max = box_max;

    retroeng::Log::info(
        "Mods", std::string(folder) + name + ": the " +
                    weapons::WeaponTable::names()[static_cast<std::size_t>(
                        record)] +
                    " in hand drawn as a model in the enhanced look");
    return model;
}

}  // namespace skynet::weapons
