// GameAssets' thumbnails and previews.

#include "editor/game_assets.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string_view>
#include <utility>

#include <imgui.h>

#include "retroeng/core/log.h"
#include "retroeng/editor/asset_preview.h"
#include "retroeng/render/renderer.h"
#include "editor/help_tips.h"
#include "editor/material_edits.h"
#include "editor/model_viewer.h"
#include "editor/music_viewer.h"
#include "editor/sound_viewer.h"
#include "editor/sprite_viewer.h"
#include "formats/bsa.h"
#include "formats/game_data.h"
#include "formats/model3d.h"
#include "audio/sound_bank.h"
#include "assets/mods/material_table.h"
#include "assets/texture_store.h"

namespace skynet::editor {

namespace {

namespace fs = std::filesystem;

using retroeng::editor::AssetEntry;
using retroeng::render::SurfacePreset;
using retroeng::render::TextureHandle;

constexpr const char* model_extension = ".3D";
constexpr int wave_columns = 512;

/// The most thumbnails kept (GPU textures, model triangles); the least recently
/// drawn go first.
constexpr int thumbnail_cap = 256;
constexpr float thumbnail_yaw = 0.6f;

/// The viewer's texture is blown up to about this many pixels across, at most
/// this many times.
constexpr int viewer_pixels = 512;
constexpr int max_blow_up = 16;
constexpr float material_combo_width = 140.0f;

// The combo's choices: the presets, then MaterialEdits::inherit.
const std::vector<std::string>& material_choices() {
    static const std::vector<std::string> choices = [] {
        std::vector<std::string> names;
        for (const SurfacePreset preset :
             {SurfacePreset::Matte, SurfacePreset::Stone,
              SurfacePreset::Concrete, SurfacePreset::Wood,
              SurfacePreset::Metal, SurfacePreset::Painted,
              SurfacePreset::Glass, SurfacePreset::Emissive}) {
            names.push_back(mods::MaterialTable::name_of(preset));
        }
        names.push_back(MaterialEdits::inherit);
        return names;
    }();
    return choices;
}

}  // namespace

// ---- thumbnails ----

bool GameAssets::draw_thumbnail(const AssetEntry& entry,
                                const retroeng::Vec2& size) {
    if (entry.kind != textures && entry.kind != sprites &&
        entry.kind != models) {
        return false;
    }

    Thumbnail& thumbnail = thumb(entry);
    if (thumbnail.mesh) {
        thumbnail.mesh->draw_still(size, thumbnail_yaw);
        return true;
    }
    if (thumbnail.image.is_none()) {
        return false;
    }
    retroeng::editor::AssetPreview::image(thumbnail.image, thumbnail.width,
                                          thumbnail.height * thumbnail.frames,
                                          size, thumbnail.frames);
    return true;
}

GameAssets::Thumbnail& GameAssets::thumb(const AssetEntry& entry) {
    auto found = thumbs_.find(entry.key());
    if (found == thumbs_.end()) {
        keep(entry.key(), make_thumbnail(entry));
        found = thumbs_.find(entry.key());
    }
    found->second.used = ++thumb_clock_;
    return found->second;
}

// Past the cap the least recently drawn goes: the rows in view were drawn last,
// so a scroll back finds them kept. Retired, not freed: this frame may draw it.
void GameAssets::keep(const std::string& key, Thumbnail thumbnail) {
    thumbnail.used = ++thumb_clock_;
    thumbs_[key] = std::move(thumbnail);
    while (static_cast<int>(thumbs_.size()) > thumbnail_cap) {
        auto oldest = std::min_element(thumbs_.begin(), thumbs_.end(),
                                       [](const auto& a, const auto& b) {
                                           return a.second.used < b.second.used;
                                       });
        retired_.push_back(std::move(oldest->second));
        thumbs_.erase(oldest);
    }
}

void GameAssets::free_retired() {
    for (Thumbnail& gone : retired_) {
        if (!gone.image.is_none() && renderer_ != nullptr) {
            renderer_->destroy(gone.image);
        }
    }
    retired_.clear();
}

GameAssets::Thumbnail GameAssets::make_thumbnail(const AssetEntry& entry) {
    if (entry.kind == models) {
        Thumbnail thumbnail;
        thumbnail.mesh = mesh(entry.id);
        return thumbnail;
    }

    const formats::TextureStackRecord* found = record(entry.id);
    if (renderer_ == nullptr || found == nullptr) {
        return Thumbnail{};
    }

    Thumbnail thumbnail;
    const std::vector<std::uint8_t> pixels = rgba(*found);
    thumbnail.image = renderer_->create_rgba_texture(
        found->width, found->height * found->frames, pixels.data(),
        pixels.size(), false);
    thumbnail.width = found->width;
    thumbnail.height = found->height;
    thumbnail.frames = found->frames;
    return thumbnail;
}

// ---- previews ----

void GameAssets::draw_preview(const AssetEntry& entry,
                              const retroeng::Vec2& size) {
    if (preview_key_ != entry.key()) {
        prepare(entry);
    }

    if (entry.kind == sprites && !image_.is_none() && sprite_view != nullptr) {
        const auto [bank, index] = record_of(entry.id);
        sprite_view->draw(
            bank, index, image_,
            SpriteFrames{image_size_.width, image_size_.height,
                         image_size_.frames, image_size_.ms_per_frame});
        return;
    }

    if ((entry.kind == textures || entry.kind == sprites) &&
        !image_.is_none()) {
        if (entry.kind == textures && materials != nullptr) {
            material_combo(*materials, entry);
        }

        const int ms = std::max(image_size_.ms_per_frame,
                                GpuTexture::fallback_ms_per_frame);
        const int frame = image_size_.frames > 1
                              ? static_cast<int>(ImGui::GetTime() * 1000.0 /
                                                 static_cast<double>(ms))
                              : 0;
        retroeng::editor::AssetPreview::image(
            image_, image_size_.width, image_size_.height * image_size_.frames,
            size, image_size_.frames, frame);
        return;
    }

    if (entry.kind == models && viewer != nullptr) {
        viewer->model_controls(entry.name);
        return;
    }

    if (entry.kind == models && mesh_ != nullptr) {
        const std::string text = std::to_string(mesh_->triangles()) +
                                 " triangles, flat colours (drag to turn)";
        ImGui::TextDisabled("%s", text.c_str());
        const ImVec2 available = ImGui::GetContentRegionAvail();
        retroeng::editor::AssetPreview::turntable(
            *mesh_, retroeng::Vec2{available.x, available.y});
        return;
    }

    if (entry.kind == sounds && sound_view != nullptr) {
        sound_view->draw();
        return;
    }

    if (entry.kind == music && music_view != nullptr) {
        music_view->draw(entry.id);
        return;
    }

    if (entry.kind == sounds && !wave_.empty()) {
        ImGui::TextDisabled("No playback: the editor has no audio mixer.");
        const ImVec2 available = ImGui::GetContentRegionAvail();
        waveform(wave_, retroeng::Vec2{available.x, available.y});
        return;
    }

    if (entry.kind == tables && text_) {
        ImGui::TextUnformatted(text_->c_str());
        return;
    }

    ImGui::TextDisabled("No preview: it does not load.");
}

void GameAssets::material_combo(MaterialEdits& edits, const AssetEntry& entry) {
    const auto [bank, record_number] = record_of(entry.id);
    const std::optional<retroeng::render::Surface> own =
        edits.own(bank, record_number);
    const std::vector<std::string>& choices = material_choices();
    const int count = static_cast<int>(choices.size());
    int chosen = own ? static_cast<int>(own->preset) : count - 1;

    std::vector<const char*> labels;
    labels.reserve(choices.size());
    for (const std::string& choice : choices) {
        labels.push_back(choice.c_str());
    }

    ImGui::BeginDisabled(!edits.mod_folder);
    ImGui::SetNextItemWidth(material_combo_width);
    if (ImGui::Combo("Material", &chosen, labels.data(), count)) {
        const std::optional<SurfacePreset> preset =
            chosen < count - 1 ? std::optional<SurfacePreset>(
                                     static_cast<SurfacePreset>(chosen))
                               : std::nullopt;
        retroeng::Log::info("Assets", edits.set(bank, record_number, preset));
    }
    help_tips::item(HelpPanel::Assets, "Material");

    ImGui::EndDisabled();
    if (!edits.mod_folder &&
        ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("No mod to write to: File > Save As picks one.");
    }

    const std::string effect =
        "In effect (ENHANCED look): " +
        MaterialEdits::describe(edits.effective(bank, record_number));
    ImGui::TextDisabled("%s", effect.c_str());
}

void GameAssets::prepare(const AssetEntry& entry) {
    forget_preview();
    preview_key_ = entry.key();
    try {
        if (entry.kind == textures || entry.kind == sprites) {
            const formats::TextureStackRecord* found = record(entry.id);
            if (renderer_ != nullptr && found != nullptr) {
                // Blown up by whole pixels first: the UI samples linearly, so
                // the art stays crisp.
                const int k = std::clamp(
                    viewer_pixels / std::max(found->width, found->height), 1,
                    max_blow_up);
                const std::vector<std::uint8_t> pixels = rgba(*found);
                const std::vector<std::uint8_t> big = blow_up(
                    pixels, found->width, found->height * found->frames, k);
                image_ = renderer_->create_rgba_texture(
                    found->width * k, found->height * found->frames * k,
                    big.data(), big.size(), false);
                image_size_ = ImageSize{found->width, found->height,
                                        found->frames, found->ms_per_frame};
            }
        } else if (entry.kind == models) {
            mesh_ = mesh(entry.id);
        } else if (entry.kind == sounds && sound_view != nullptr) {
            sound_view->select(entry.id, sound_bytes(entry.id).value_or(
                                             std::vector<std::uint8_t>{}));
        } else if (entry.kind == sounds) {
            wave_ = wave(entry.id);
        } else if (entry.kind == tables) {
            const std::vector<std::uint8_t> bytes = table_file(entry.id).second;
            text_ = std::string(reinterpret_cast<const char*>(bytes.data()),
                                bytes.size());
        }
    } catch (const std::exception& failure) {
        retroeng::Log::warn(
            "Assets", entry.key() + ": no preview (" + failure.what() + ")");
    }
}

void GameAssets::forget() {
    forget_preview();
    for (auto& [key, thumbnail] : thumbs_) {
        (void)key;
        if (!thumbnail.image.is_none() && renderer_ != nullptr) {
            renderer_->destroy(thumbnail.image);
        }
    }
    thumbs_.clear();
    free_retired();
}

void GameAssets::forget_preview() {
    if (!image_.is_none() && renderer_ != nullptr) {
        renderer_->destroy(image_);
    }

    preview_key_.clear();
    image_ = TextureHandle::none();
    image_size_ = ImageSize{};
    mesh_.reset();
    wave_.clear();
    text_.reset();
}

std::unique_ptr<retroeng::editor::MeshPreview> GameAssets::mesh(
    const std::string& name) {
    const std::optional<formats::Model3D> model =
        data_.load_model(name + model_extension);
    if (!model) {
        return nullptr;
    }

    std::vector<retroeng::Vec3> corners;
    std::vector<retroeng::Vec3> colours;
    const std::vector<formats::ModelVertex>& vertices = model->vertices();
    for (const formats::ModelFace& face : model->faces()) {
        const retroeng::Vec3 tint =
            face.is_solid_colour()
                ? palette_colour(face.texture & 0xFF)
                : average(face.texture_bank(), face.texture_record());
        for (const std::array<int, 3>& triangle :
             formats::Model3D::triangle_fan(face)) {
            const int ia = face.indices[static_cast<std::size_t>(triangle[0])];
            const int ib = face.indices[static_cast<std::size_t>(triangle[1])];
            const int ic = face.indices[static_cast<std::size_t>(triangle[2])];
            if (ia >= static_cast<int>(vertices.size()) ||
                ib >= static_cast<int>(vertices.size()) ||
                ic >= static_cast<int>(vertices.size())) {
                continue;
            }

            for (const int index : {ia, ib, ic}) {
                const formats::Vec3f up =
                    formats::Model3D::to_y_up(vertices[index]);
                corners.push_back(retroeng::Vec3{up.x, up.y, up.z});
                colours.push_back(tint);
            }
        }
    }
    return std::make_unique<retroeng::editor::MeshPreview>(std::move(corners),
                                                           std::move(colours));
}

retroeng::Vec3 GameAssets::palette_colour(int index) {
    const formats::Palette& colours = palette();
    return retroeng::Vec3{static_cast<float>(colours.r(index)),
                          static_cast<float>(colours.g(index)),
                          static_cast<float>(colours.b(index))} /
           255.0f;
}

retroeng::Vec3 GameAssets::average(int bank, int record_index) {
    const std::pair<int, int> key{bank, record_index};
    const auto found = averages_.find(key);
    if (found != averages_.end()) {
        return found->second;
    }

    retroeng::Vec3 sum;
    int count = 0;
    const formats::TextureStackRecord* source = nullptr;
    for (const formats::TextureStackRecord& candidate : bank_records(bank)) {
        if (candidate.index == record_index) {
            source = &candidate;
            break;
        }
    }
    if (source != nullptr) {
        for (const std::uint8_t index : source->pixels) {
            if (index != 0) {
                sum += palette_colour(index);
                ++count;
            }
        }
    }

    const retroeng::Vec3 mean = count > 0 ? sum / static_cast<float>(count)
                                          : retroeng::Vec3{0.6f, 0.6f, 0.6f};
    averages_.emplace(key, mean);
    return mean;
}

std::vector<std::uint8_t> GameAssets::blow_up(
    const std::vector<std::uint8_t>& pixels, int width, int height, int k) {
    if (k == 1) {
        return pixels;
    }

    std::vector<std::uint8_t> big(pixels.size() * static_cast<std::size_t>(k) *
                                  static_cast<std::size_t>(k));
    for (int y = 0; y < height * k; ++y) {
        for (int x = 0; x < width * k; ++x) {
            const std::size_t from =
                (static_cast<std::size_t>(y / k) * width + x / k) * 4;
            const std::size_t to =
                (static_cast<std::size_t>(y) * width * k + x) * 4;
            for (std::size_t i = 0; i < 4; ++i) {
                big[to + i] = pixels[from + i];
            }
        }
    }
    return big;
}

std::optional<std::vector<std::uint8_t>> GameAssets::sound_bytes(
    const std::string& name) {
    const std::unique_ptr<formats::BsaArchive> opened =
        data_.open_archive(audio::SoundBank::archive);
    if (!opened) {
        return std::nullopt;
    }
    std::optional<std::vector<std::uint8_t>> bytes = opened->read(name);
    if (!bytes || bytes->empty()) {
        return std::nullopt;
    }
    return bytes;
}

std::vector<float> GameAssets::wave(const std::string& name) {
    const std::unique_ptr<formats::BsaArchive> opened =
        data_.open_archive(audio::SoundBank::archive);
    if (!opened) {
        return {};
    }
    std::optional<std::vector<std::uint8_t>> bytes = opened->read(name);
    if (!bytes || bytes->empty()) {
        return {};
    }

    std::vector<float> levels(std::min<std::size_t>(
        static_cast<std::size_t>(wave_columns), bytes->size()));
    for (std::size_t column = 0; column < levels.size(); ++column) {
        const std::size_t from = column * bytes->size() / levels.size();
        const std::size_t to = (column + 1) * bytes->size() / levels.size();
        for (std::size_t i = from; i < to; ++i) {
            const float level = std::fabs(static_cast<float>(
                                    static_cast<int>((*bytes)[i]) - 128)) /
                                128.0f;
            levels[column] = std::max(levels[column], level);
        }
    }
    return levels;
}

void GameAssets::waveform(const std::vector<float>& levels,
                          const retroeng::Vec2& size) {
    const retroeng::Vec2 area{std::max(size.x, 64.0f), std::max(size.y, 32.0f)};
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(area.x, area.y));
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImU32 colour = ImGui::GetColorU32(ImGuiCol_PlotLines);
    const float middle = at.y + area.y * 0.5f;
    const float width = static_cast<float>(levels.size());
    for (std::size_t column = 0; column < levels.size(); ++column) {
        const float x =
            at.x + (static_cast<float>(column) + 0.5f) * area.x / width;
        const float half = std::max(levels[column] * area.y * 0.5f, 0.5f);
        list->AddLine(ImVec2(x, middle - half), ImVec2(x, middle + half),
                      colour);
    }
}

}  // namespace skynet::editor
