#include "world/behaviour/behaviour_model.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

#include "formats/bsa.h"
#include "world/behaviour/act_rules.h"

namespace skynet::behaviour {
namespace {

constexpr float two_pi = 6.28318530717958647692f;

std::string upper(std::string text) {
    for (char& c : text) {
        c = static_cast<char>(
            std::toupper(static_cast<unsigned char>(c)));
    }
    return text;
}

}  // namespace

formats::TransfrmPrs BehaviourModel::load_transfrm(
    const formats::GameData& data) {
    const std::vector<std::uint8_t> empty;
    if (!data.exists("MDMDBRIF.BSA")) {
        return formats::TransfrmPrs::parse(empty);
    }

    std::unique_ptr<formats::BsaArchive> brif =
        data.open_archive("MDMDBRIF.BSA");
    if (!brif) {
        return formats::TransfrmPrs::parse(empty);
    }
    const std::optional<std::vector<std::uint8_t>> bytes =
        brif->read("TRANSFRM.PRS");
    return formats::TransfrmPrs::parse(bytes ? *bytes : empty);
}

retroeng::Vec3 BehaviourModel::position(const formats::MapEntity& e) {
    return retroeng::Vec3{static_cast<float>(e.x),
                          -static_cast<float>(e.y),
                          -static_cast<float>(e.z)};
}

retroeng::Mat4 BehaviourModel::placement(const retroeng::Vec3& euler,
                                         const retroeng::Vec3& position) {
    return retroeng::Mat4::create_rotation_y(euler.y * two_pi / 2048.0f) *
           retroeng::Mat4::create_rotation_x(euler.x * two_pi / 2048.0f) *
           retroeng::Mat4::create_rotation_z(-euler.z * two_pi / 2048.0f) *
           retroeng::Mat4::create_translation(position);
}

retroeng::Vec3 BehaviourModel::euler(const formats::MapEntity& e) {
    return retroeng::Vec3{static_cast<float>(e.pitch & 0x7FF),
                          static_cast<float>(e.yaw & 0x7FF),
                          static_cast<float>(e.roll & 0x7FF)};
}

const formats::MapEntity* BehaviourModel::link_of(
    const formats::MapFile& map, const formats::MapEntity& e) {
    if (e.link_next <= 0 || e.link_next == e.file_offset) {
        return nullptr;
    }
    return map.try_get_entity_at(e.link_next);
}

std::set<int> BehaviourModel::chain_targets(const formats::MapFile& map) {
    std::set<int> targets;
    for (const formats::MapEntity& e : map.entities()) {
        if (e.marker_type < 0 && link_of(map, e) != nullptr) {
            targets.insert(e.link_next);
        }
    }
    return targets;
}

bool BehaviourModel::has_stages(const formats::MapFile& map,
                                const formats::MapEntity& e,
                                const formats::TransfrmPrs& transfrm) {
    return e.variant() == formats::MapEntityVariant::Mesh &&
           !transfrm.stages_of(map.entity_name(e)).empty();
}

NodeKind BehaviourModel::kind_of(const formats::MapFile& map,
                                 const formats::MapEntity& e,
                                 const formats::TransfrmPrs& transfrm,
                                 const std::set<int>& targeted) {
    if (e.marker_type >= 0) {
        return NodeKind::None;
    }

    const bool mesh = e.variant() == formats::MapEntityVariant::Mesh;
    const int act = e.act_type;
    if (ActRules::is_mover(act)) {
        // A jump moves any record (0x13832f -> ObjSetPos): Bishop's pictures
        // swap (#59).
        const bool jump = ActRules::mover(act)->family == MoverFamily::Jump;
        return mesh || jump ? NodeKind::Mover : NodeKind::Raw;
    }

    if (ActRules::is_destructible(act) || has_stages(map, e, transfrm)) {
        return mesh ? NodeKind::Destructible : NodeKind::Raw;
    }

    if (ActRules::is_trigger(act)) {
        return NodeKind::Trigger;
    }

    switch (act) {
        case ActRules::exit_act:
            return NodeKind::Exit;
        case ActRules::sound_loop:
            return NodeKind::SoundLoop;
        case ActRules::voice:
            return NodeKind::Voice;
        default:
            break;
    }

    if (ActRules::sound_one_shot().find(act) !=
        ActRules::sound_one_shot().end()) {
        return NodeKind::SoundCue;
    }

    if (act >= ActRules::hint_first && act <= ActRules::hint_last) {
        return NodeKind::Message;
    }

    if (act >= ActRules::objective_first && act <= ActRules::fail) {
        return NodeKind::Objective;
    }

    if (mesh && (e.hit_points > 0 || (e.state_byte & 6) != 0 ||
                 act == ActRules::demolish)) {
        return NodeKind::Damageable;
    }

    if (act > 0 && act < ActRules::spent_first) {
        return NodeKind::Raw;
    }

    return link_of(map, e) != nullptr ||
                   targeted.find(e.file_offset) != targeted.end()
               ? NodeKind::Raw
               : NodeKind::None;
}

bool BehaviourModel::is_dynamic(const formats::MapFile& map,
                                const formats::MapEntity& e,
                                const formats::TransfrmPrs& transfrm) {
    if (e.variant() != formats::MapEntityVariant::Mesh) {
        return false;
    }

    const int act = e.act_type;
    return ActRules::is_mover(act) || ActRules::is_destructible(act) ||
           act == ActRules::demolish || has_stages(map, e, transfrm) ||
           (e.state_byte & 6) != 0 || e.hit_points > 0 || is_switch(e);
}

bool BehaviourModel::is_switch(const formats::MapEntity& e) {
    return e.variant() == formats::MapEntityVariant::Mesh &&
           e.act_type == ActRules::prox_gate &&
           (e.state_byte & ActRules::wall_button_bit) != 0;
}

std::vector<std::string> BehaviourModel::stage_meshes(
    const formats::MapFile& map, const formats::MapEntity& e,
    const formats::TransfrmPrs& transfrm) {
    const std::string name = map.entity_name(e);
    std::vector<std::string> stages = transfrm.stages_of(name);
    if (!stages.empty()) {
        for (std::string& stage : stages) {
            stage = upper(std::move(stage));
        }
        return stages;
    }
    return {name};
}

}  // namespace skynet::behaviour
