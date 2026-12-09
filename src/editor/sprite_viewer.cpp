#include "editor/sprite_viewer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

#include <imgui.h>

#include "retroeng/editor/asset_preview.h"
#include "editor/help_tips.h"
#include "editor/model_viewer.h"
#include "editor/play_key.h"
#include "gameplay/campaign/pickup_table.h"
#include "render/level.h"
#include "assets/mods/sprite_models.h"
#include "world/sprite_rules.h"
#include "assets/texture_store.h"
#include "gameplay/weapons/weapon_data.h"

namespace skynet::editor {
namespace {

/// A number as C#'s default double text writes it ("0", "90", "4.5").
std::string number_text(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%g", value);
    return text;
}

/// "0.#": up to one decimal, no trailing zero.
std::string one_decimal(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f", value);
    std::string out = text;
    if (out.size() > 2 && out.compare(out.size() - 2, 2, ".0") == 0) {
        out.resize(out.size() - 2);
    }
    return out;
}

std::string without_prefix(std::string text) {
    const std::string prefix = "Str_";
    for (std::size_t at = text.find(prefix); at != std::string::npos;
         at = text.find(prefix, at)) {
        text.erase(at, prefix.size());
    }
    return text;
}

}  // namespace

int SpriteUsage::index_of(int bank, int record) {
    return (bank << record_bits) | record;
}

float SpriteUsage::units_per_texel(int sprite) {
    return SpriteRules::is_item(sprite) ? SpriteRules::item_scale
                                              : SpriteRules::sprite_scale;
}

std::optional<std::string> SpriteUsage::item(int sprite) {
    const std::shared_ptr<const std::map<int, campaign::PickupItem>>
        items = campaign::PickupTable::items();
    if (!items) {
        return std::nullopt;
    }
    const auto found = items->find(sprite);
    if (found == items->end()) {
        return std::nullopt;
    }
    const campaign::PickupItem& item = found->second;

    std::vector<std::string> parts;
    if (item.weapon >= 0) {
        std::string name;
        if (item.weapon < weapons::WeaponTable::weapon_count) {
            name = weapons::WeaponTable::names()[item.weapon];
        } else {
            name = std::to_string(item.weapon);
        }
        parts.push_back("weapon " + name);
    }
    if (item.pool >= 0 && item.amount > 0) {
        parts.push_back(std::to_string(item.amount) + " ammo (pool " +
                        std::to_string(item.pool) + ")");
    }
    if (item.heal_percent > 0) {
        parts.push_back("heals " + std::to_string(item.heal_percent) + "%");
    }
    if (item.armour > 0) {
        parts.push_back("armour " + std::to_string(item.armour));
    }

    const std::string name = without_prefix(item.message_key);
    if (parts.empty()) {
        return name;
    }
    std::string line = name + ": ";
    for (std::size_t i = 0; i < parts.size(); ++i) {
        line += (i > 0 ? ", " : "") + parts[i];
    }
    return line;
}

std::vector<OutlinerItem> SpriteUsage::uses(
    const std::vector<std::pair<std::string, const formats::MapFile*>>& maps,
    int sprite) {
    std::vector<OutlinerItem> found;
    for (const auto& [instance, map] : maps) {
        if (map == nullptr) {
            continue;
        }
        for (const formats::MapEntity& entity : map->entities()) {
            if (entity.variant() == formats::MapEntityVariant::Sprite &&
                !entity.is_marker() && entity.sprite_index == sprite) {
                found.push_back(OutlinerItem{instance, entity.file_offset});
            }
        }
    }
    return found;
}

SpriteViewer::SpriteViewer(SpriteHost& host, ModelViewer* viewer)
    : host_(&host), viewer_(viewer) {}

std::string SpriteViewer::sprite_key(int bank, int record) {
    return mods::SpriteModels::key_of(SpriteUsage::index_of(bank, record));
}

void SpriteViewer::draw(int bank, int record,
                        retroeng::render::TextureHandle image,
                        const SpriteFrames& frames) {
    const std::string key = sprite_key(bank, record);
    if (key != key_) {
        key_ = key;
        playing_ = true;
        frame_ = 0;
        frame_start_ = ImGui::GetTime();
    }

    const int sprite = SpriteUsage::index_of(bank, record);
    header(key, bank, record, sprite, frames);
    uses(sprite);
    mapping(key, static_cast<float>(frames.height) *
                     SpriteUsage::units_per_texel(sprite));
    playback(frames.frames, frames.ms_per_frame);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    retroeng::editor::AssetPreview::image(
        image, frames.width, frames.height * frames.frames,
        retroeng::Vec2{avail.x, avail.y}, frames.frames, frame_);
}

void SpriteViewer::header(const std::string& key, int bank, int record,
                          int sprite, const SpriteFrames& frames) {
    const float units = SpriteUsage::units_per_texel(sprite);
    ImGui::TextUnformatted(key.c_str());
    ImGui::SameLine();
    const std::string frames_text =
        std::to_string(frames.frames) + (frames.frames == 1 ? " frame" : " frames") +
        (frames.frames > 1
             ? " @ " + std::to_string(frames.ms_per_frame) + " ms"
             : "");
    ImGui::TextDisabled("TEXTURE.%03d #%03d   %d x %d px, %s", bank, record,
                        frames.width, frames.height, frames_text.c_str());
    const std::string world =
        "In the world: " + one_decimal(frames.width * units) + " x " +
        one_decimal(frames.height * units) + " units (" +
        one_decimal(units) + " a texel)";
    ImGui::TextUnformatted(world.c_str());
}

void SpriteViewer::uses(int sprite) {
    if (std::optional<std::string> item = SpriteUsage::item(sprite)) {
        ImGui::TextUnformatted(("Pickup: " + *item).c_str());
    }

    const std::optional<std::vector<OutlinerItem>> uses = host_->uses(sprite);
    if (!uses) {
        ImGui::TextDisabled(
            "Open a mission to see its entities using this sprite.");
        return;
    }

    if (uses->empty()) {
        ImGui::TextUnformatted("Not on the open mission's maps.");
        return;
    }

    ImGui::TextUnformatted(
        ("On the open mission: " + std::to_string(uses->size()) +
         (uses->size() == 1 ? " entity" : " entities"))
            .c_str());
    const float height = std::min(
        uses_height, static_cast<float>(uses->size()) *
                             ImGui::GetTextLineHeightWithSpacing() +
                         4.0f);
    if (ImGui::BeginChild("##spriteUses", ImVec2(0.0f, height))) {
        for (const OutlinerItem& use : *uses) {
            const std::string label =
                use.instance + "  @" + std::to_string(use.entity);
            if (ImGui::Selectable(label.c_str())) {
                host_->jump_to(use);
            }
        }
    }
    ImGui::EndChild();
}

void SpriteViewer::mapping(const std::string& key, float height) {
    const std::optional<std::string> mod = host_->save_mod();
    ImGui::BeginDisabled(!mod.has_value());
    if (ImGui::Button("Replace with 3D model...")) {
        host_->replace_sprite(key);
    }
    ImGui::EndDisabled();
    if (!mod && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("No mod to write to: File > Save As picks one.");
    }

    const std::optional<data::SpriteModelRow> row = host_->mapped(key);
    if (!row) {
        return;
    }

    ImGui::TextColored(
        ImVec4(0.55f, 0.85f, 0.55f, 1.0f),
        "3D (enhanced look): %s  scale %s, yaw %s, spin %s, bob %s, offsetY %s",
        row->model.c_str(), number_text(row->scale).c_str(),
        number_text(row->yaw).c_str(), number_text(row->spin).c_str(),
        number_text(row->bob).c_str(), number_text(row->offset_y).c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton(help_texts::label(HelpPanel::Assets, "Edit row"))) {
        host_->edit_row(key);
    }
    help_tips::item(HelpPanel::Assets, "Edit row");

    if (viewer_ != nullptr) {
        viewer_->sprite_model(*row, height);
    }
}

void SpriteViewer::playback(int frames, int ms_per_frame) {
    if (frames <= 1) {
        frame_ = 0;
        return;
    }

    const double now = ImGui::GetTime();
    const int ms = std::max(ms_per_frame, GpuTexture::fallback_ms_per_frame);
    if (playing_ && (now - frame_start_) * 1000.0 >= ms) {
        frame_ = (frame_ + 1) % frames;
        frame_start_ = now;
    }

    if (ImGui::Button("<")) {
        playing_ = false;
        frame_ = (frame_ + frames - 1) % frames;
    }

    ImGui::SameLine();
    if (ImGui::Button(playing_ ? "Pause###play" : "Play###play")) {
        playing_ = !playing_;
        frame_start_ = now;
    }
    PlayKey::tooltip();
    if (PlayKey::handle(*this, PlayKey::read(PlayFocus::AssetViewer))) {
        frame_start_ = now;
    }

    ImGui::SameLine();
    if (ImGui::Button(">")) {
        playing_ = false;
        frame_ = (frame_ + 1) % frames;
    }

    ImGui::SameLine();
    ImGui::TextUnformatted(
        ("frame " + std::to_string(frame_ + 1) + "/" + std::to_string(frames))
            .c_str());
}

}  // namespace skynet::editor
