#pragma once

// Port of SkyNet.Edit/RobotAssets.cs: the Assets panel's "Robots" (editor-tools
// plan, T2): one entry per whole robot (an enemy type with a model that is no
// other type's segment or wreck part), grouped by AI state, previewed by the
// editor's ModelViewer assembled as in game, its parts listed under it
// (parts()); replaced whole in a mod through the viewer (RobotModelEdits).
//
// A robot has no file a mod copies (the replacement is models/NAME.robot.glb,
// written by the viewer), so its entries have no path and Override is refused
// with NoRobotPath; its thumbnail is the panel's placeholder.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "retroeng/editor/asset_browser.h"

namespace skynet::formats {
class AisData;
struct EnemyType;
}  // namespace skynet::formats

namespace skynet::enemies {
struct RobotAnim;
}  // namespace skynet::enemies

namespace skynet::editor {

class ModelViewer;

/// What a robot's part is to it.
enum class RobotPartKind {
    Segment,  ///< A child segment, assembled on the robot (a head, a turret).
    Wreck,    ///< A wreck part thrown when it dies.
};

/// A part of a robot type: what it is, its enemy type and its .3D name
/// ("T-REXHED").
struct RobotPart {
    RobotPartKind kind = RobotPartKind::Segment;
    int type = -1;
    std::string model;
};

/// An AIS block of a robot and the clip of its whole-robot model the game
/// plays for it (none: the rest pose).
struct RobotClipRow {
    std::string block;
    std::optional<std::string> clip;
};

class RobotAssets final : public retroeng::editor::AssetSource {
public:
    static constexpr const char* robots = "Robots";

    /// Why a robot cannot be copied into a mod (the button's tooltip); the C#
    /// message verbatim.
    static constexpr const char* no_robot_path =
        "A mod replaces a robot with models/NAME.robot.glb: the viewer's "
        "Replace with glTF... writes it (Export as glTF gives a start).";

    /// A type's entry id: "037".
    static std::string id(int type);

    /// Robot `type`'s parts: its segments depth first as the game assembles
    /// them (the root not included), then its wreck parts once each.
    static std::vector<RobotPart> parts(const formats::AisData& ais, int type);

    /// Each block in `anims` and the clip of `clips` the game plays for it.
    static std::vector<RobotClipRow> clip_map(
        const std::vector<enemies::RobotAnim>& anims,
        const std::vector<std::string>& clips);

    explicit RobotAssets(std::shared_ptr<const formats::AisData> ais,
                         ModelViewer* viewer = nullptr);

    // ---- AssetSource ----
    std::vector<std::string> kinds() const override;
    std::vector<retroeng::editor::AssetEntry> enumerate(
        const std::string& kind) override;
    void draw_preview(const retroeng::editor::AssetEntry& entry,
                      const retroeng::Vec2& size) override;
    bool draw_thumbnail(const retroeng::editor::AssetEntry& entry,
                        const retroeng::Vec2& size) override;
    std::optional<std::string> path_of(
        const retroeng::editor::AssetEntry& entry) override;
    std::optional<std::string> override_blocker(
        const retroeng::editor::AssetEntry& entry) override;
    std::vector<std::string> override_asset(
        const retroeng::editor::AssetEntry& entry,
        const std::string& mod_folder) override;

private:
    /// Segments nest as deep as the game assembles them (Enemy.AddSegments); a
    /// table that loops stops there.
    static constexpr int max_depth = 4;

    /// The type an entry id names; none when it is not an id ("037").
    static std::optional<int> type_of(const std::string& id);

    /// A part's .3D name: the type's model in capitals (its name when it has
    /// none), "T-REXHED".
    static std::string model_of(const formats::EnemyType& type);

    /// The segments of `type` depth first, up to the game's depth
    /// (Enemy.AddSegments).
    static void segments(const formats::AisData& ais,
                         const formats::EnemyType& type, int depth,
                         std::vector<RobotPart>& parts);

    std::shared_ptr<const formats::AisData> ais_;
    ModelViewer* viewer_ = nullptr;
};

}  // namespace skynet::editor
