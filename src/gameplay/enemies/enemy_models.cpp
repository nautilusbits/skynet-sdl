#include "gameplay/enemies/enemy_models.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <utility>

#include "formats/bsa.h"

namespace skynet::enemies {

using formats::Model3D;

std::string EnemyModels::lower(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(
            std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

const EnemyModelInfo* EnemyModels::get(const std::string& file,
                                       const std::string& look) {
    if (!look.empty()) {
        return looked(file, look);
    }

    if (file.empty() || data_ == nullptr) {
        return nullptr;
    }

    const auto cached = cache_.find(lower(file));
    if (cached != cache_.end()) {
        return cached->second.get();
    }

    std::optional<std::vector<std::uint8_t>> bytes;
    const char* archives[] = {"MDMDENMS.BSA", "MDMDOBJS.BSA"};
    for (const char* archive_name : archives) {
        if ((bytes && !bytes->empty()) || !data_->exists(archive_name)) {
            continue;
        }

        const std::unique_ptr<formats::BsaArchive> archive =
            data_->open_archive(archive_name);
        if (archive) {
            bytes = archive->read(file);
        }
    }

    std::shared_ptr<EnemyModelInfo> info;
    if (bytes && !bytes->empty()) {
        const std::optional<Model3D> model = Model3D::parse(*bytes);
        if (model) {
            info = std::make_shared<EnemyModelInfo>(
                describe(file, std::make_shared<const Model3D>(*model)));
        }
    }
    cache_[lower(file)] = info;
    return info.get();
}

const EnemyModelInfo* EnemyModels::looked(const std::string& file,
                                          const std::string& look) {
    // The DOS model under a look's name (cached by the look; the "*" keeps it
    // apart from file names).
    const std::string key = "*" + lower(look);
    const auto cached = cache_.find(key);
    if (cached != cache_.end()) {
        return cached->second.get();
    }

    std::shared_ptr<EnemyModelInfo> info;
    const EnemyModelInfo* dos = get(file);
    if (dos != nullptr) {
        info = std::make_shared<EnemyModelInfo>(*dos);
        info->file = look;
    }
    cache_[key] = info;
    return info.get();
}

EnemyModelInfo EnemyModels::describe(
    const std::string& file, std::shared_ptr<const Model3D> model) {
    EnemyModelInfo info;
    info.file = file;
    info.model = std::move(model);

    const int frames =
        std::max(1, static_cast<int>(info.model->frames().size()));
    const int living =
        frames < 6 ? frames
                   : static_cast<int>(std::ceil(static_cast<float>(frames) *
                                                2.0f / 3.0f));
    float foot = std::numeric_limits<float>::max();
    info.tips.assign(static_cast<std::size_t>(frames), retroeng::Vec3{});
    retroeng::physics::Box bounds = retroeng::physics::Box::empty();

    for (int f = 0; f < frames; ++f) {
        const std::vector<formats::ModelVertex>& vertices =
            info.model->frames()[static_cast<std::size_t>(f)];
        float best = -1.0f;
        for (const formats::ModelVertex& vertex : vertices) {
            const formats::Vec3f model_point = Model3D::to_y_up(vertex);
            const retroeng::Vec3 point{model_point.x, model_point.y,
                                       model_point.z};
            if (f < living) {
                foot = std::min(foot, point.y);
            }

            if (f == 0) {
                bounds = bounds.include(point);
            }

            const float length = point.length_squared();
            if (length > best) {
                best = length;
                info.tips[static_cast<std::size_t>(f)] = point;
            }
        }
    }

    if (bounds.is_empty()) {
        bounds = retroeng::physics::Box{retroeng::Vec3{}, retroeng::Vec3{}};
    }

    info.frames = frames;
    info.foot_y = foot == std::numeric_limits<float>::max() ? 0.0f : foot;
    info.bounds = bounds;
    return info;
}

}  // namespace skynet::enemies
