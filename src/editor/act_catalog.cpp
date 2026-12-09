// ActCatalog: every act the port decodes, its name and fixed parameters.

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "editor/trigger_graph.h"
#include "editor/trigger_text.h"

namespace skynet::editor {

namespace {

using behaviour::ActKind;
using behaviour::ActRule;
using behaviour::ActRules;
using behaviour::MoverFamily;
using behaviour::MoverParams;
using trigger_text::hex2;

const char* family_name(MoverFamily family) {
    switch (family) {
        case MoverFamily::Slide:
            return "slide";
        case MoverFamily::Swing:
            return "swing";
        case MoverFamily::Jump:
            return "jump";
        case MoverFamily::Slide5F:
            return "slide5f";
        case MoverFamily::Rot:
            return "rot";
    }
    return "slide";
}

// The parameters the act id fixes: the slot's config words as the handler reads
// them.
std::vector<GraphParam> fixed_params(int id) {
    const ActRule& rule = ActRules::rule(id);
    auto fixed = [](std::string name, int value) {
        GraphParam p;
        p.name = std::move(name);
        p.type = ParamType::Int;
        p.value = value;
        p.min = value;
        p.max = value;
        return p;
    };
    auto text = [](std::string name, std::string value) {
        GraphParam p;
        p.name = std::move(name);
        p.type = ParamType::Text;
        p.text = std::move(value);
        return p;
    };

    switch (rule.kind) {
        case ActKind::Mover: {
            const std::optional<MoverParams> worked = ActRules::mover(id);
            if (!worked) {
                return {};
            }
            const MoverParams& m = *worked;
            return {
                text("motion", family_name(m.family)),
                text("axis",
                     std::string(
                         1, "XYZ"[m.axis >= 0 && m.axis < 3 ? m.axis : 0])),
                fixed("travel", static_cast<int>(m.span)),
                fixed("direction", static_cast<int>(m.sign)),
                fixed("speed", static_cast<int>(m.speed)),
            };
        }
        case ActKind::Light:
            return {text("op", ActRules::light_op(id))};
        case ActKind::Destructible:
            return {text("stages", id == ActRules::destruct_ramp
                                       ? "ramp while armed"
                                       : "one per enable")};
        case ActKind::Hint:
            return {fixed("hint", rule.p6 + 1)};
        case ActKind::Objective:
            return {fixed("objective", rule.p6 + 1)};
        case ActKind::Relay:
            return {fixed("at count", rule.p4)};
        case ActKind::Water:
            return {fixed("delta", rule.p4), fixed("partner act", rule.p6)};
        case ActKind::SoundCue:
            return {fixed("sound", rule.p4)};
        case ActKind::ProxGate:
            return {fixed("reach", rule.p6)};
        case ActKind::ProxChain:
            return {fixed("radius", rule.p4)};
        default:
            return {};
    }
}

std::string build_act_catalog_entry_name(int id) {
    return hex2(id) + " " + TriggerChains::act_text(id);
}

const std::vector<ActInfo>& catalog() {
    static const std::vector<ActInfo> list = [] {
        std::vector<ActInfo> all;
        for (const int id : TriggerChains::known_acts()) {
            ActInfo info;
            info.id = id;
            info.name = build_act_catalog_entry_name(id);
            info.kind = ActRules::rule(id).kind;
            info.family = TriggerChains::family(id);
            info.origin = ActOrigin::Dos;
            info.fixed = fixed_params(id);
            all.push_back(std::move(info));
        }
        return all;
    }();
    return list;
}

const std::map<int, const ActInfo*>& catalog_by_id() {
    static const std::map<int, const ActInfo*> index = [] {
        std::map<int, const ActInfo*> map;
        for (const ActInfo& info : catalog()) {
            map[info.id] = &info;
        }
        return map;
    }();
    return index;
}

ActInfo undecoded(int id) {
    ActInfo info;
    info.id = id;
    info.name = build_act_catalog_entry_name(id);
    info.kind = ActRules::rule(id).kind;
    info.family = TriggerChains::family(id);
    info.origin = ActOrigin::Dos;
    info.fixed = fixed_params(id);
    return info;
}

}  // namespace

const std::vector<ActInfo>& ActCatalog::all() {
    return catalog();
}

const ActInfo& ActCatalog::info(int id) {
    const auto& index = catalog_by_id();
    const auto found = index.find(id);
    if (found != index.end()) {
        return *found->second;
    }
    static std::map<int, ActInfo> made;
    const auto cached = made.find(id);
    if (cached != made.end()) {
        return cached->second;
    }
    return made.emplace(id, undecoded(id)).first->second;
}

bool ActCatalog::is_known(int id) {
    const auto& index = catalog_by_id();
    return index.find(id) != index.end();
}

}  // namespace skynet::editor
