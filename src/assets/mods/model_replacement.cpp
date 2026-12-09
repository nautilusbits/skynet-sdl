#include "assets/mods/model_replacement.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>

#include "retroeng/core/json.h"
#include "retroeng/core/log.h"
#include "retroeng/core/virtual_file_system.h"

namespace skynet::mods {

namespace {

using retroeng::JsonItem;
using retroeng::Vec4;

bool is_blank(std::string_view text) {
    for (const char c : text) {
        const bool space = c == ' ' || c == '\t' || c == '\n' || c == '\r' ||
                           c == '\f' || c == '\v';
        if (!space) {
            return false;
        }
    }
    return true;
}

/// int.TryParse (digits only): no sign, no whitespace, fits an int.
bool parse_digits(std::string_view text, int& value) {
    if (text.empty()) {
        return false;
    }
    long long result = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') {
            return false;
        }
        result = result * 10 + (c - '0');
        if (result > std::numeric_limits<int>::max()) {
            return false;
        }
    }
    value = static_cast<int>(result);
    return true;
}

std::vector<int> range_of(std::string_view range) {
    const std::size_t dash = range.find('-', 1);
    int from = 0;
    int to = 0;
    if (dash == std::string_view::npos ||
        !parse_digits(range.substr(0, dash), from) ||
        !parse_digits(range.substr(dash + 1), to) || to < from ||
        to - from >= ModelSidecar::max_frame_range) {
        throw std::runtime_error("frames '" + std::string(range) +
                                 "' (\"first-last\", at most " +
                                 std::to_string(ModelSidecar::max_frame_range) +
                                 " frames, or \"all\")");
    }

    std::vector<int> frames;
    frames.reserve(static_cast<std::size_t>(to - from + 1));
    for (int frame = from; frame <= to; ++frame) {
        frames.push_back(frame);
    }
    return frames;
}

/// Frame numbers and "first-last" ranges in a list, one range alone, or "all".
std::pair<std::vector<int>, bool> frame_list(const JsonItem& value) {
    std::string word;
    if (value.try_string(word)) {
        if (word == "all") {
            return {{}, true};
        }
        return {range_of(word), false};
    }

    std::vector<int> frames;
    for (const retroeng::JsonPtr& item : value.as_array().items()) {
        std::string range;
        if (item->try_string(range)) {
            const std::vector<int> more = range_of(range);
            frames.insert(frames.end(), more.begin(), more.end());
        } else {
            frames.push_back(item->as_int(0, std::numeric_limits<int>::max()));
        }
    }

    std::vector<int> distinct;
    for (const int frame : frames) {
        if (std::find(distinct.begin(), distinct.end(), frame) ==
            distinct.end()) {
            distinct.push_back(frame);
        }
    }
    return {std::move(distinct), false};
}

Vec3 vector_of(const JsonItem& value) {
    const std::vector<float> parts =
        value.to_array([](const JsonItem& item) {
            return static_cast<float>(item.as_double());
        });
    if (parts.size() != 3) {
        throw std::runtime_error("a vector needs 3 numbers");
    }
    return Vec3{parts[0], parts[1], parts[2]};
}

const char* fit_name(ModelFit fit) {
    switch (fit) {
        case ModelFit::None:
            return "None";
        case ModelFit::Height:
            return "Height";
        case ModelFit::Width:
            return "Width";
        case ModelFit::Box:
            return "Box";
        case ModelFit::Stretch:
            return "Stretch";
    }
    return "Height";
}

float finite(float value) { return std::isfinite(value) ? value : 1.0f; }

float ratio(float want, float have) {
    return have > 1e-6f && want > 1e-6f ? want / have
                                        : std::numeric_limits<float>::infinity();
}

}  // namespace

bool ModelSidecar::FrameModel::covers(int frame) const {
    return all || std::find(frames.begin(), frames.end(), frame) !=
                      frames.end();
}

ModelSidecar ModelSidecar::defaults() {
    ModelSidecar sidecar;
    sidecar.rotation = Vec3{0.0f, 0.0f, 0.0f};
    sidecar.fit = ModelFit::Height;
    sidecar.scale = 1.0f;
    sidecar.align = ModelAlign::Base;
    sidecar.offset = Vec3{0.0f, 0.0f, 0.0f};
    sidecar.frames = {0};
    sidecar.lod = LodSettings::defaults();
    return sidecar;
}

ModelSidecar ModelSidecar::parse(formats::ByteSpan json) {
    if (json.size == 0) {
        return parse(std::string_view{});
    }
    return parse(std::string_view(
        reinterpret_cast<const char*>(json.data), json.size));
}

ModelSidecar ModelSidecar::parse(std::string_view json) {
    const JsonItem root = JsonItem::parse(json, true).as_object();

    ModelSidecar sidecar = defaults();
    for (const retroeng::JsonMember& member : root.members()) {
        const std::string& key = member.first;
        const JsonItem& value = *member.second;
        if (key == "rotation") {
            sidecar.rotation = vector_of(value);
        } else if (key == "offset") {
            sidecar.offset = vector_of(value);
        } else if (key == "scale") {
            sidecar.scale = static_cast<float>(value.as_double());
        } else if (key == "fit") {
            const std::string word = value.as_string();
            if (word == "none") {
                sidecar.fit = ModelFit::None;
            } else if (word == "height") {
                sidecar.fit = ModelFit::Height;
            } else if (word == "width") {
                sidecar.fit = ModelFit::Width;
            } else if (word == "box") {
                sidecar.fit = ModelFit::Box;
            } else if (word == "stretch") {
                sidecar.fit = ModelFit::Stretch;
            } else {
                throw std::runtime_error(
                    "fit '" + word +
                    "' (none, height, width, box or stretch)");
            }
        } else if (key == "align") {
            const std::string word = value.as_string();
            if (word == "base") {
                sidecar.align = ModelAlign::Base;
            } else if (word == "centre" || word == "center") {
                sidecar.align = ModelAlign::Centre;
            } else if (word == "origin") {
                sidecar.align = ModelAlign::Origin;
            } else {
                throw std::runtime_error("align '" + word +
                                         "' (base, centre or origin)");
            }
        } else if (key == "lod") {
            sidecar.lod = LodSettings::parse(value);
        } else if (key == "frames") {
            const std::pair<std::vector<int>, bool> list = frame_list(value);
            sidecar.frames = list.first;
            sidecar.all_frames = list.second;
        } else if (key == "frameModels") {
            sidecar.frame_models.clear();
            for (const retroeng::JsonPtr& item : value.as_array().items()) {
                std::optional<std::string> model;
                std::optional<std::pair<std::vector<int>, bool>> frames;
                for (const retroeng::JsonMember& entry :
                     item->as_object().members()) {
                    if (entry.first == "model") {
                        model = entry.second->as_string();
                    } else if (entry.first == "frames") {
                        frames = frame_list(*entry.second);
                    } else if (entry.first == "comment") {
                        continue;
                    } else {
                        throw std::runtime_error(
                            "frameModels: unknown key '" + entry.first + "'");
                    }
                }

                if (!model || is_blank(*model) ||
                    model->find_first_of("/\\.") != std::string::npos) {
                    throw std::runtime_error(
                        "frameModels: each needs a \"model\", a file name in "
                        "models/ without folder or extension");
                }

                if (!frames) {
                    throw std::runtime_error("frameModels: '" + *model +
                                             "' needs \"frames\"");
                }

                ModelSidecar::FrameModel frame_model;
                frame_model.model = *model;
                frame_model.frames = frames->first;
                frame_model.all = frames->second;
                sidecar.frame_models.push_back(std::move(frame_model));
            }
        } else if (key == "comment" || key == "source" || key == "licence" ||
                   key == "license") {
            continue;
        } else {
            throw std::runtime_error("unknown key '" + key + "'");
        }
    }

    if (!(sidecar.scale > 0.0f) || !std::isfinite(sidecar.scale)) {
        throw std::runtime_error("scale must be a positive number");
    }

    return sidecar;
}

Mat4 ModelSidecar::placement(const retroeng::GltfModel& gltf,
                             const std::pair<Vec3, Vec3>& dos) const {
    constexpr float degrees = 3.14159265358979323846f / 180.0f;
    const Mat4 turn =
        Mat4::create_rotation_x(rotation.x * degrees) *
        Mat4::create_rotation_y(rotation.y * degrees) *
        Mat4::create_rotation_z(rotation.z * degrees);

    Vec3 min{std::numeric_limits<float>::max(),
             std::numeric_limits<float>::max(),
             std::numeric_limits<float>::max()};
    Vec3 max{std::numeric_limits<float>::lowest(),
             std::numeric_limits<float>::lowest(),
             std::numeric_limits<float>::lowest()};
    for (const retroeng::GltfPrimitive& primitive : gltf.primitives) {
        for (const Vec3& position : primitive.positions) {
            const Vec3 placed = retroeng::transform(position, turn);
            min = retroeng::min(min, placed);
            max = retroeng::max(max, placed);
        }
    }

    if (min.x > max.x) {
        min = Vec3{0.0f, 0.0f, 0.0f};
        max = Vec3{0.0f, 0.0f, 0.0f};
    }

    const Vec3 size = max - min;
    const Vec3 dos_size = dos.second - dos.first;
    const auto fit_ratio = [](float want, float have) {
        return ratio(want, have);
    };
    float fit = 1.0f;
    switch (this->fit) {
        case ModelFit::Height:
            fit = fit_ratio(dos_size.y, size.y);
            break;
        case ModelFit::Width:
            fit = fit_ratio(std::max(dos_size.x, dos_size.z),
                            std::max(size.x, size.z));
            break;
        case ModelFit::Box:
            fit = std::min(fit_ratio(dos_size.x, size.x),
                           std::min(fit_ratio(dos_size.y, size.y),
                                    fit_ratio(dos_size.z, size.z)));
            break;
        case ModelFit::None:
        case ModelFit::Stretch:
            break;
    }
    fit = finite(fit);

    Vec3 scale{fit * this->scale, fit * this->scale, fit * this->scale};
    if (this->fit == ModelFit::Stretch) {
        scale = Vec3{finite(fit_ratio(dos_size.x, size.x)),
                     finite(fit_ratio(dos_size.y, size.y)),
                     finite(fit_ratio(dos_size.z, size.z))} *
                this->scale;
    }

    Vec3 at{0.0f, 0.0f, 0.0f};
    if (align == ModelAlign::Base) {
        at = Vec3{(dos.first.x + dos.second.x) / 2.0f, dos.first.y,
                  (dos.first.z + dos.second.z) / 2.0f} -
             Vec3{(min.x + max.x) / 2.0f, min.y, (min.z + max.z) / 2.0f} *
                 scale;
    } else if (align == ModelAlign::Centre) {
        at = (dos.first + dos.second) * 0.5f - (min + max) * 0.5f * scale;
    }

    return turn * Mat4::create_scale(scale) *
           Mat4::create_translation(at + offset);
}

bool ModelReplacement::covers(int frame) const {
    return sidecar.all_frames ||
           std::find(sidecar.frames.begin(), sidecar.frames.end(), frame) !=
               sidecar.frames.end();
}

const ModelReplacement* ModelReplacement::for_frame(int frame) const {
    for (const auto& entry : frame_models) {
        if (entry.first.covers(frame)) {
            return entry.second.get();
        }
    }
    return covers(frame) ? this : nullptr;
}

std::shared_ptr<ModelReplacement> ModelReplacement::load(
    retroeng::VirtualFileSystem& vfs, const std::string& name,
    const ModelSidecar& sidecar) {
    return load(vfs, name, std::optional<ModelSidecar>(sidecar));
}

std::shared_ptr<ModelReplacement> ModelReplacement::load(
    retroeng::VirtualFileSystem& vfs, const std::string& name) {
    FileCache files;
    std::shared_ptr<ModelReplacement> replacement =
        load(vfs, name, std::nullopt, &files);
    if (!replacement || replacement->sidecar.frame_models.empty()) {
        return replacement;
    }

    // A frame model's own sidecar is not read: the main model's places it.
    // Files they share (one atlas for 41 frames) are read once; a frame drawn
    // as the main model is (the same materials and images) draws with its
    // surfaces, so their textures are made once.
    for (const ModelSidecar::FrameModel& entry :
         replacement->sidecar.frame_models) {
        if (std::shared_ptr<ModelReplacement> model =
                load(vfs, entry.model, replacement->sidecar, &files,
                     replacement.get())) {
            replacement->frame_models.emplace_back(entry, std::move(model));
        } else {
            retroeng::Log::warn(
                "Mods", "models/" + name + ".json: frame model '" +
                            entry.model +
                            "' is missing or does not read; its frames are "
                            "drawn as the others");
        }
    }

    return replacement;
}

std::vector<int> ModelReplacement::material_map_of(
    const std::vector<retroeng::GltfMaterial>& level,
    const std::vector<retroeng::GltfMaterial>& main) {
    std::vector<int> map(level.size(), -1);
    for (std::size_t i = 0; i < level.size(); ++i) {
        int named = -1;
        for (std::size_t j = 0; j < main.size() && named < 0; ++j) {
            if (!level[i].name.empty() && level[i].name == main[j].name) {
                named = static_cast<int>(j);
            }
        }

        map[i] = named >= 0 ? named
                            : (i < main.size() ? static_cast<int>(i) : -1);
    }
    return map;
}

namespace {

/// `surfaces` drawn with their own textures (copies keep the originals'
/// look()).
std::vector<ReplacementSurface> copies_of(
    const std::vector<ReplacementSurface>& surfaces) {
    std::vector<ReplacementSurface> copies = surfaces;
    for (std::size_t i = 0; i < copies.size(); ++i) {
        copies[i].origin = &surfaces[i].look();
    }
    return copies;
}

bool same_material(const retroeng::GltfMaterial& a,
                   const retroeng::GltfMaterial& b) {
    return a.name == b.name && a.base_colour == b.base_colour &&
           a.base_colour_image == b.base_colour_image &&
           a.alpha_mode == b.alpha_mode && a.alpha_cutoff == b.alpha_cutoff &&
           a.double_sided == b.double_sided && a.metallic == b.metallic &&
           a.roughness == b.roughness &&
           a.metallic_roughness_image == b.metallic_roughness_image &&
           a.normal_image == b.normal_image &&
           a.normal_scale == b.normal_scale &&
           a.occlusion_image == b.occlusion_image &&
           a.occlusion_strength == b.occlusion_strength &&
           a.emissive_image == b.emissive_image && a.emissive == b.emissive &&
           a.emissive_strength == b.emissive_strength &&
           a.physical == b.physical;
}

/// Whether `a` and `b` have the same materials and images (a frame of an
/// animated avatar: one atlas, one material).
bool same_look(const retroeng::GltfModel& a, const retroeng::GltfModel& b) {
    return std::equal(a.materials.begin(), a.materials.end(),
                      b.materials.begin(), b.materials.end(), same_material) &&
           a.images == b.images;
}

/// A model's levels of detail: models/NAME.lodN.glb up to the first missing
/// (one that does not read is logged and ends the list). They share `main`'s
/// sidecar and surfaces, their materials matched by name.
std::vector<std::shared_ptr<ModelReplacement>> load_levels(
    retroeng::VirtualFileSystem& vfs, const std::string& name,
    const ModelReplacement& main) {
    std::vector<std::shared_ptr<ModelReplacement>> levels;
    for (int level = 1; level <= LodSettings::max_levels; ++level) {
        const std::string path =
            "models/" + LodSettings::file_name(name, level) + ".glb";
        if (!LodSettings::same_mod(vfs, "models/" + name + ".glb", path)) {
            break;
        }
        std::optional<std::vector<std::uint8_t>> bytes =
            vfs.try_read_all_bytes(path);
        if (!bytes) {
            break;
        }

        try {
            const std::size_t slash = path.rfind('/');
            const std::string folder =
                slash == std::string::npos ? std::string()
                                           : path.substr(0, slash + 1);
            retroeng::GltfModel model = retroeng::Gltf::load(
                *bytes,
                [&vfs, &folder](const std::string& uri)
                    -> std::optional<std::vector<std::uint8_t>> {
                    try {
                        return vfs.try_read_all_bytes(folder + uri);
                    } catch (const std::exception&) {
                        return std::nullopt;
                    }
                });
            auto replacement = std::make_shared<ModelReplacement>();
            replacement->name = main.name;
            replacement->model = std::move(model);
            replacement->sidecar = main.sidecar;
            replacement->surfaces = copies_of(main.surfaces);
            replacement->material_map = ModelReplacement::material_map_of(
                replacement->model.materials, main.model.materials);
            retroeng::Log::info(
                "Mods", path + ": " +
                            std::to_string(replacement->model.triangles()) +
                            " triangles");
            levels.push_back(std::move(replacement));
        } catch (const std::exception& e) {
            retroeng::Log::warn("Mods", path + ": " + e.what() +
                                            "; levels from here not drawn");
            break;
        }
    }

    return levels;
}

}  // namespace

std::shared_ptr<ModelReplacement> ModelReplacement::load(
    retroeng::VirtualFileSystem& vfs, const std::string& name,
    const std::optional<ModelSidecar>& sidecar, FileCache* files,
    const ModelReplacement* look) {
    const std::string dir = "models/";
    std::string path;
    std::vector<std::uint8_t> bytes;
    if (std::optional<std::vector<std::uint8_t>> glb =
            vfs.try_read_all_bytes(dir + name + ".glb")) {
        path = dir + name + ".glb";
        bytes = std::move(*glb);
    } else if (std::optional<std::vector<std::uint8_t>> gltf =
                   vfs.try_read_all_bytes(dir + name + ".gltf")) {
        path = dir + name + ".gltf";
        bytes = std::move(*gltf);
    } else {
        return nullptr;
    }

    try {
        // Beside the file ("sprites/X" reads models/sprites/URI).
        const std::size_t slash = name.rfind('/');
        const std::string folder =
            dir + (slash == std::string::npos ? std::string()
                                              : name.substr(0, slash + 1));
        retroeng::GltfModel model = retroeng::Gltf::load(
            bytes, [&vfs, &folder, files](const std::string& uri)
                       -> std::optional<std::vector<std::uint8_t>> {
                try {
                    const std::string file = folder + uri;
                    if (files == nullptr) {
                        return vfs.try_read_all_bytes(file);
                    }

                    const auto read = files->find(file);
                    if (read != files->end()) {
                        return read->second;
                    }
                    return files->emplace(file, vfs.try_read_all_bytes(file))
                        .first->second;
                } catch (const std::exception&) {
                    return std::nullopt;
                }
            });

        ModelSidecar placed;
        if (sidecar) {
            placed = *sidecar;
        } else if (std::optional<std::vector<std::uint8_t>> json =
                       vfs.try_read_all_bytes(dir + name + ".json")) {
            placed = ModelSidecar::parse(formats::ByteSpan{*json});
        } else {
            placed = ModelSidecar::defaults();
        }

        auto replacement = std::make_shared<ModelReplacement>();
        replacement->name = name;
        replacement->model = std::move(model);
        replacement->sidecar = placed;
        if (look != nullptr && same_look(replacement->model, look->model)) {
            replacement->surfaces = copies_of(look->surfaces);
        } else {
            replacement->surfaces.reserve(
                replacement->model.materials.size() + 1);
            for (const retroeng::GltfMaterial& material :
                 replacement->model.materials) {
                replacement->surfaces.push_back(ReplacementSurface::build(
                    path, replacement->model, material));
            }
            // glTF's default material (a primitive without one): white,
            // opaque, one-sided.
            replacement->surfaces.push_back(ReplacementSurface::build(
                path, replacement->model, retroeng::GltfMaterial{}));
        }

        retroeng::Log::info(
            "Mods", path + ": " +
                        std::to_string(replacement->model.triangles()) +
                        " triangles, " +
                        std::to_string(replacement->model.materials.size()) +
                        " materials, fit " + fit_name(placed.fit) +
                        ", scale " + std::to_string(placed.scale));
        replacement->lods = load_levels(vfs, name, *replacement);
        return replacement;
    } catch (const std::exception& e) {
        // Any fault of the mod's file (a broken glTF, an image too big, a
        // buffer it lies about) leaves the DOS model in place; the game goes
        // on.
        retroeng::Log::warn("Mods", path + ": " + e.what() +
                                        "; the DOS model stays");
        return nullptr;
    }
}

}  // namespace skynet::mods
