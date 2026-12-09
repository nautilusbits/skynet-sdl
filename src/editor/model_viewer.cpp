#include "editor/model_viewer.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <imgui.h>

#include "retroeng/render/renderer.h"
#include "formats/game_data.h"
#include "editor/help_tips.h"
#include "editor/play_key.h"
#include "editor/robot_assets.h"
#include "editor/robot_tables.h"
#include "render/level.h"
#include "assets/mods/mod_content.h"
#include "assets/mods/replacement_mesh.h"
#include "assets/mods/robot_replacement.h"
#include "assets/mods/sprite_models.h"
#include "assets/texture_store.h"

namespace skynet::editor {
namespace {

using retroeng::Vec3;

constexpr float start_yaw = 0.6f;
constexpr float start_pitch = 0.3f;
constexpr float drag_speed = 0.5f;
constexpr float scale_speed = 0.01f;
constexpr float min_scale = 0.001f;
constexpr float max_scale = 1000.0f;
constexpr float field_width = 220.0f;

const ImVec4 replaced_colour{0.55f, 0.85f, 0.55f, 1.0f};
const ImVec4 error_colour{1.0f, 0.5f, 0.4f, 1.0f};

const char* const source_labels[] = {"AIS block", "All .3D frames"};
const char* const fit_labels[] = {"none", "height", "width", "box", "stretch"};
const char* const align_labels[] = {"base", "centre", "origin"};

const char* const no_mod =
    "No mod to write to: File > Save As picks one.";

std::string join_names(const std::vector<std::string>& parts,
                       const char* separator) {
    std::string line;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        line += (i > 0 ? separator : "") + parts[i];
    }
    return line;
}

}  // namespace

ModelViewer::ModelViewer(retroeng::render::Renderer& renderer,
                         formats::GameData& data)
    : renderer_(&renderer), data_(&data), models_(&data), view_(renderer) {}

ModelViewer::~ModelViewer() = default;

void ModelViewer::sprite_model(const data::SpriteModelRow& row, float height) {
    subject_key_.reset();
    subject_.reset();
    sprite_ = std::make_pair(row, height);
    controls_shown_ = true;
}

void ModelViewer::model_controls(const std::string& file) {
    use("model:" + file,
        [this, file] { return ModelSubject::for_model(models_, file); });
    replacement(file, ModelTarget::Prop);
    controls();
}

void ModelViewer::robot_controls(const formats::AisData& ais, int type) {
    use("robot:" + std::to_string(type), [this, &ais, type] {
        return ModelSubject::for_robot(ais, models_, type);
    });

    std::optional<std::string> name;
    if (type >= 0 && type < static_cast<int>(ais.types().size())) {
        name = ModelReplace::name_of(
            ais.types()[static_cast<std::size_t>(type)].model_file);
        for (char& c : *name) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
    }
    if (name) {
        whole_robot(ais, type, *name);
    }

    controls();
    if (name) {
        clips(*name);
        parts(ais, type);
    }

    // The enemy row and AI parameters as read-only property tables
    // (RobotTables::draw).
    if (subject_) {
        if (const formats::EnemyType* type_row = subject_->type()) {
            RobotTables::draw(*type_row);
        }
    }
}

void ModelViewer::whole_robot(const formats::AisData& ais, int type,
                              const std::string& name) {
    const std::optional<std::string> folder =
        host_ != nullptr ? host_->save_folder() : std::nullopt;
    replaced_ = mods::ModContent::robot(name) != nullptr;
    const RobotModelState state =
        host_ != nullptr ? host_->robot_state(name) : RobotModelState::None;
    const std::string path = ModelReplace::glb_path(name, ModelTarget::Robot);
    if (host_ != nullptr) {
        robot_actions(*host_, type, name, folder, state);
    }

    std::string line;
    switch (state) {
        case RobotModelState::Unsaved:
            line = "Replaced by " + path + " (unsaved: File > Save writes it)";
            break;
        case RobotModelState::Reverted:
            line = "Original (unsaved: File > Save deletes " + path + ")";
            break;
        case RobotModelState::Saved:
            line = "Replaced by " + path + " (save mod)";
            break;
        case RobotModelState::None:
            line = replaced_
                       ? "Replaced by " + path + " (another mod)"
                       : "Original: Replace with glTF... puts one model in "
                         "place of the whole robot.";
            break;
    }
    ImGui::TextColored(replaced_ ? replaced_colour
                                 : ImGui::GetStyleColorVec4(
                                       ImGuiCol_TextDisabled),
                       "%s", line.c_str());

    std::vector<std::string> shared;
    for (const formats::EnemyType& other : ais.types()) {
        if (other.index == type) {
            continue;
        }
        const std::string model = ModelReplace::name_of(other.model_file);
        const bool same =
            model.size() == name.size() &&
            std::equal(model.begin(), model.end(), name.begin(),
                       [](char a, char b) {
                           return std::tolower(static_cast<unsigned char>(a)) ==
                                  std::tolower(static_cast<unsigned char>(b));
                       });
        if (same) {
            shared.push_back(std::to_string(other.index));
        }
    }
    if (!shared.empty()) {
        const std::string line_shared =
            "Also drawn for the robot types built on " + name + ": " +
            join_names(shared, ", ");
        ImGui::TextDisabled("%s", line_shared.c_str());
    }

    if (!replaced_) {
        return;
    }

    ImGui::SameLine();
    ImGui::Checkbox("Show original", &show_original_);
    if (host_ != nullptr && !host_->enhanced()) {
        ImGui::TextDisabled(
            "Drawn unlit: its materials show in the ENHANCED look.");
        ImGui::SameLine();
        if (ImGui::SmallButton("Switch to ENHANCED")) {
            host_->use_enhanced();
        }
    }
}

void ModelViewer::robot_actions(ModelHost& host, int type,
                                const std::string& name,
                                const std::optional<std::string>& folder,
                                RobotModelState state) {
    if (ImGui::Button("Export as glTF...")) {
        host.export_robot(type);
    }

    if (ImGui::IsItemHovered()) {
        const std::string tip =
            name +
            ".robot.glb: the robot assembled, a joint per segment, a clip per "
            "AIS block. Edit it, then Replace with glTF...";
        ImGui::SetTooltip("%s", tip.c_str());
    }

    ImGui::SameLine();
    ImGui::BeginDisabled(!folder.has_value());
    if (ImGui::Button("Replace with glTF...")) {
        host.replace_model(name, ModelTarget::Robot);
    }

    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (!folder) {
            ImGui::SetTooltip("%s", no_mod);
        } else {
            const std::string tip =
                "One .glb or .gltf for the whole robot, " +
                ModelReplace::glb_path(name, ModelTarget::Robot) +
                " in the save mod (File > Save writes it)";
            ImGui::SetTooltip("%s", tip.c_str());
        }
    }

    ImGui::SameLine();
    ImGui::BeginDisabled(state != RobotModelState::Saved &&
                         state != RobotModelState::Unsaved);
    if (ImGui::Button("Revert to original")) {
        host.remove_model(name, ModelTarget::Robot);
    }

    ImGui::EndDisabled();
}

void ModelViewer::clips(const std::string& name) {
    if (!subject_ || subject_->anims().empty()) {
        return;
    }

    const std::shared_ptr<const mods::RobotReplacement> replacement =
        mods::ModContent::robot(name);
    const ImGuiTreeNodeFlags open =
        replacement != nullptr ? ImGuiTreeNodeFlags_DefaultOpen
                               : ImGuiTreeNodeFlags_None;
    if (!ImGui::CollapsingHeader("Clips", open)) {
        return;
    }

    if (replacement == nullptr) {
        std::vector<std::string> names;
        names.reserve(subject_->anims().size());
        for (const enemies::RobotAnim& anim : subject_->anims()) {
            names.push_back(anim.name);
        }
        const std::string line =
            "A replacement's clips by name: " + join_names(names, ", ") +
            " (docs/modding.md, Robot template).";
        ImGui::TextWrapped("%s", line.c_str());
        return;
    }

    std::vector<std::string> names;
    names.reserve(replacement->model().clips().size());
    for (const retroeng::AnimatedClip& clip : replacement->model().clips()) {
        names.push_back(clip.name);
    }
    if (!ImGui::BeginTable("##clips", 2,
                           ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                               ImGuiTableFlags_SizingStretchProp)) {
        return;
    }

    ImGui::TableSetupColumn("AIS block");
    ImGui::TableSetupColumn("plays clip");
    ImGui::TableHeadersRow();
    for (const RobotClipRow& row :
         RobotAssets::clip_map(subject_->anims(), names)) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(row.block.c_str());
        ImGui::TableSetColumnIndex(1);
        if (!row.clip) {
            ImGui::TextColored(error_colour, "(rest pose)");
            continue;
        }
        ImGui::TextUnformatted(row.clip->c_str());
    }

    ImGui::EndTable();
}

void ModelViewer::parts(const formats::AisData& ais, int type) {
    const std::vector<RobotPart> list = RobotAssets::parts(ais, type);
    if (list.empty()) {
        return;
    }
    const std::string header = "Parts (" + std::to_string(list.size()) + ")";
    if (!ImGui::CollapsingHeader(header.c_str())) {
        return;
    }

    ImGui::TextDisabled(
        "Each part's .3D, replaced alone (a static mesh per frame) in its "
        "viewer.");
    for (std::size_t i = 0; i < list.size(); ++i) {
        const RobotPart& part = list[i];
        ImGui::PushID(static_cast<int>(i));
        if (ImGui::SmallButton("Open") && host_ != nullptr) {
            host_->open_model(part.model);
        }

        ImGui::SameLine();
        const std::string line =
            std::string(part.kind == RobotPartKind::Segment ? "segment"
                                                            : "wreck") +
            "  " + part.model + "  (type " + std::to_string(part.type) + ")";
        ImGui::TextUnformatted(line.c_str());
        ImGui::PopID();
    }
}

void ModelViewer::use(
    const std::string& key,
    const std::function<std::unique_ptr<ModelSubject>()>& make) {
    sprite_.reset();
    replaced_ = false;
    if (subject_key_ && *subject_key_ == key) {
        return;
    }

    subject_key_ = key;
    subject_ = make();
    yaw_ = start_yaw;
    pitch_ = start_pitch;
    zoom_ = 1.0f;
}

void ModelViewer::controls() {
    controls_shown_ = true;
    if (!subject_) {
        ImGui::TextDisabled("No preview: it does not load.");
        return;
    }

    ModelSubject& subject = *subject_;
    ImGui::TextDisabled(
        "%d part(s) assembled, %d .3D frame(s); drawn in the Model Viewer "
        "window",
        static_cast<int>(subject.parts().size()), subject.model_frames());

    int source = static_cast<int>(subject.source());
    ImGui::BeginDisabled(subject.anims().empty());
    ImGui::SetNextItemWidth(140.0f);
    if (ImGui::Combo("##source", &source, source_labels,
                     static_cast<int>(std::size(source_labels)))) {
        subject.show(static_cast<PlaybackSource>(source));
    }
    ImGui::EndDisabled();
    help_tips::item(HelpPanel::Assets, "source");
    if (subject.source() == PlaybackSource::Block) {
        ImGui::SameLine();
        anim_combo(subject);
    }

    if (ImGui::Button("<")) {
        subject.step_by(-1);
    }

    ImGui::SameLine();
    if (ImGui::Button(subject.playing() ? "Pause###play" : "Play###play")) {
        subject.toggle_play();
    }
    PlayKey::tooltip();
    PlayKey::poll(subject, PlayFocus::AssetViewer);

    ImGui::SameLine();
    if (ImGui::Button(">")) {
        subject.step_by(1);
    }

    ImGui::SameLine();
    int step = subject.step();
    ImGui::SetNextItemWidth(
        std::max(ImGui::GetContentRegionAvail().x - 90.0f, 60.0f));
    if (ImGui::SliderInt("##step", &step, 0,
                         std::max(0, subject.steps() - 1))) {
        subject.set_playing(false);
        subject.go_to(step);
    }

    ImGui::SameLine();
    const std::string frame = "frame " + std::to_string(subject.frame());
    ImGui::TextUnformatted(frame.c_str());
}

void ModelViewer::replacement(const std::string& model, ModelTarget target) {
    const std::string name = ModelReplace::name_of(model);
    const std::optional<std::string> folder =
        host_ != nullptr ? host_->save_folder() : std::nullopt;
    std::shared_ptr<const mods::ModelReplacement> prop;
    if (target == ModelTarget::Prop) {
        prop = mods::ModContent::model(name);
        replaced_ = prop != nullptr;
    } else {
        replaced_ = mods::ModContent::robot(name) != nullptr;
    }
    const bool own = folder && ModelReplace::has(*folder, name, target);
    if (host_ != nullptr) {
        actions(*host_, name, target, folder, own);
    }

    if (!replaced_) {
        const std::string path = ModelReplace::glb_path(name, target);
        ImGui::TextDisabled(
            "No replacement: a mod's %s draws instead in the enhanced look.",
            path.c_str());
        return;
    }

    const std::string path = ModelReplace::glb_path(name, target);
    ImGui::TextColored(replaced_colour, "Replaced by %s (%s), enhanced look",
                       path.c_str(), own ? "save mod" : "another mod");
    ImGui::SameLine();
    ImGui::Checkbox("Show original", &show_original_);
    if (host_ != nullptr && !host_->enhanced()) {
        ImGui::TextDisabled(
            "Drawn unlit: its materials show in the ENHANCED look.");
        ImGui::SameLine();
        if (ImGui::SmallButton("Switch to ENHANCED")) {
            host_->use_enhanced();
        }
    }

    if (prop != nullptr) {
        sidecar(name, *prop, own);
    }
}

void ModelViewer::actions(ModelHost& host, const std::string& name,
                          ModelTarget target,
                          const std::optional<std::string>& folder, bool own) {
    if (ImGui::Button(target == ModelTarget::Robot ? "Export template..."
                                                   : "Export glTF...")) {
        host.export_model(name);
    }

    if (ImGui::IsItemHovered()) {
        const std::string tip =
            target == ModelTarget::Robot
                ? name +
                      ".robot.glb: a joint per segment, a clip per AIS block. "
                      "Edit it, then Replace with 3D model..."
                : name + ".glb: a start for its replacement";
        ImGui::SetTooltip("%s", tip.c_str());
    }

    ImGui::SameLine();
    ImGui::BeginDisabled(!folder.has_value());
    if (ImGui::Button("Replace with 3D model...")) {
        host.replace_model(name, target);
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (!folder) {
            ImGui::SetTooltip("%s", no_mod);
        } else {
            const std::string tip = "Copies a .glb into the save mod as " +
                                    join_names(ModelReplace::paths(name, target),
                                               " + ");
            ImGui::SetTooltip("%s", tip.c_str());
        }
    }

    ImGui::SameLine();
    ImGui::BeginDisabled(!own);
    if (ImGui::Button("Remove replacement")) {
        host.remove_model(name, target);
    }
    ImGui::EndDisabled();
}

void ModelViewer::sidecar(const std::string& name,
                          const mods::ModelReplacement& read, bool own) {
    Draft draft;
    if (!draft_ || draft_->read != &read) {
        draft = Draft{read.sidecar, &read,
                      ModelReplace::frames_text(read.sidecar.frames,
                                                read.sidecar.all_frames),
                      std::nullopt};
    } else {
        draft = *draft_;
    }

    bool commit = false;
    ImGui::BeginDisabled(!own || host_ == nullptr);
    if (ImGui::BeginTable("##sidecar", 2,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("field", ImGuiTableColumnFlags_WidthFixed,
                                70.0f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);

        Vec3 rotation = draft.sidecar.rotation;
        row("rotation");
        ImGui::DragFloat3("##rotation", &rotation.x, drag_speed, -360.0f,
                          360.0f, "%.1f");
        commit = ImGui::IsItemDeactivatedAfterEdit() || commit;
        draft.sidecar.rotation = rotation;

        int fit = static_cast<int>(draft.sidecar.fit);
        row("fit");
        if (ImGui::Combo("##fit", &fit, fit_labels,
                         static_cast<int>(std::size(fit_labels)))) {
            draft.sidecar.fit = static_cast<mods::ModelFit>(fit);
            commit = true;
        }
        help_tips::item(HelpPanel::Assets, "fit");

        float scale = draft.sidecar.scale;
        row("scale");
        ImGui::DragFloat("##scale", &scale, scale_speed, min_scale, max_scale,
                         "%.3f");
        commit = ImGui::IsItemDeactivatedAfterEdit() || commit;
        draft.sidecar.scale = std::clamp(scale, min_scale, max_scale);

        int align = static_cast<int>(draft.sidecar.align);
        row("align");
        if (ImGui::Combo("##align", &align, align_labels,
                         static_cast<int>(std::size(align_labels)))) {
            draft.sidecar.align = static_cast<mods::ModelAlign>(align);
            commit = true;
        }
        help_tips::item(HelpPanel::Assets, "align");

        Vec3 offset = draft.sidecar.offset;
        row("offset");
        ImGui::DragFloat3("##offset", &offset.x, drag_speed, 0.0f, 0.0f,
                          "%.1f");
        commit = ImGui::IsItemDeactivatedAfterEdit() || commit;
        draft.sidecar.offset = offset;

        // Frames as typed ("all", "0, 2-5"), read as the game reads them when
        // the field is left.
        char frames[256] = {};
        std::snprintf(frames, sizeof(frames), "%s", draft.frames.c_str());
        row("frames");
        ImGui::InputTextWithHint("##frames", "all, or 0, 2-5", frames,
                                 sizeof(frames));
        help_tips::item(HelpPanel::Assets, "frames");
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            try {
                const std::pair<std::vector<int>, bool> parsed =
                    ModelReplace::parse_frames(frames);
                draft.sidecar.frames = parsed.first;
                draft.sidecar.all_frames = parsed.second;
                commit = true;
                draft.error.reset();
            } catch (const std::invalid_argument& error) {
                draft.error = error.what();
            }
        }

        draft.frames = frames;
        ImGui::EndTable();
    }

    ImGui::EndDisabled();
    if (draft.error) {
        const std::string line = "frames: " + *draft.error;
        ImGui::TextColored(error_colour, "%s", line.c_str());
    }

    if (!draft.sidecar.frame_models.empty()) {
        std::vector<std::string> models;
        models.reserve(draft.sidecar.frame_models.size());
        for (const mods::ModelSidecar::FrameModel& frame :
             draft.sidecar.frame_models) {
            models.push_back(frame.model);
        }
        const std::string line = "frameModels: " +
                                 join_names(models, ", ") +
                                 " (kept; edit the .json)";
        ImGui::TextDisabled("%s", line.c_str());
    }

    draft_ = draft;
    if (commit && host_ != nullptr) {
        host_->set_sidecar(name, draft.sidecar);
    }
}

void ModelViewer::row(const char* field) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted(field);
    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(
        std::min(ImGui::GetContentRegionAvail().x, field_width));
}

void ModelViewer::anim_combo(ModelSubject& subject) {
    const std::vector<enemies::RobotAnim>& anims = subject.anims();
    if (anims.empty()) {
        return;
    }

    const int index =
        std::clamp(subject.anim_index(), 0, static_cast<int>(anims.size()) - 1);
    ImGui::SetNextItemWidth(
        std::max(ImGui::GetContentRegionAvail().x, 120.0f));
    if (!ImGui::BeginCombo("##anim",
                           label(anims[static_cast<std::size_t>(index)])
                               .c_str())) {
        return;
    }

    for (int i = 0; i < static_cast<int>(anims.size()); ++i) {
        if (ImGui::Selectable(label(anims[static_cast<std::size_t>(i)]).c_str(),
                              i == subject.anim_index())) {
            subject.select(i);
        }
    }

    ImGui::EndCombo();
}

std::string ModelViewer::label(const enemies::RobotAnim& anim) {
    const std::vector<formats::AisAnimFrame>& frames = anim.block.frames;
    if (frames.empty()) {
        return anim.name;
    }
    return anim.name + ": frames " +
           std::to_string(frames.front().frame) + ".." +
           std::to_string(frames.back().frame) + " (" +
           std::to_string(frames.size()) + " steps, " +
           std::to_string(anim.block.fps()) + " fps)##" +
           std::to_string(anim.block.va);
}

}  // namespace skynet::editor
