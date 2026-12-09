// TriggerChains: the acts in words and the chains of records the next links
// make.

#include <algorithm>
#include <array>
#include <cstdio>
#include <optional>
#include <set>
#include <string>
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
using formats::MapEntity;
using formats::MapFile;
using trigger_text::hex2;
using trigger_text::number;

std::string rounded(float value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.0f", static_cast<double>(value));
    return text;
}

std::string mover_text(int act) {
    const std::optional<MoverParams> worked = ActRules::mover(act);
    if (!worked) {
        return "slide";
    }
    const MoverParams& m = *worked;
    const char axis = "XYZ"[m.axis >= 0 && m.axis < 3 ? m.axis : 0];
    const char* sign = m.sign > 0.0f ? "+" : "-";
    switch (m.family) {
        case MoverFamily::Rot:
            return m.spins()
                       ? std::string("spin ") + axis
                       : std::string("turn ") + axis + " " + rounded(m.span);
        case MoverFamily::Swing:
            return "swing " + std::string(1, axis) + " " + sign +
                   rounded(m.span);
        case MoverFamily::Jump:
            return "jump " + std::string(1, axis) + " " + sign +
                   rounded(m.span);
        default:
            return "slide " + std::string(1, axis) + " " + sign +
                   rounded(m.span);
    }
}

LinkFamily act_family(int act) {
    switch (ActRules::rule(act).kind) {
        case ActKind::ProxGate:
        case ActKind::ProxChain:
        case ActKind::Relay:
            return LinkFamily::Trigger;
        case ActKind::Mover:
        case ActKind::Water:
            return LinkFamily::Mover;
        case ActKind::Light:
            return LinkFamily::Light;
        case ActKind::Exit:
            return LinkFamily::Exit;
        case ActKind::Objective:
        case ActKind::Hint:
        case ActKind::Fail:
            return LinkFamily::Mission;
        case ActKind::Destructible:
        case ActKind::Demolish:
        case ActKind::Spawn:
            return LinkFamily::Destruction;
        case ActKind::SoundCue:
        case ActKind::SoundLoop:
        case ActKind::Voice:
            return LinkFamily::Sound;
        default:
            return LinkFamily::Other;
    }
}

}  // namespace

std::string TriggerChains::act_name(int act) {
    return hex2(act) + " " + act_text(act);
}

std::string TriggerChains::act_title(int act) {
    return act_text(act) + "  (" + hex2(act) + ")";
}

std::string TriggerChains::act_text(int act) {
    const ActRule& rule = ActRules::rule(act);
    switch (rule.kind) {
        case ActKind::None:
            return "none";
        case ActKind::Light:
            return std::string("light ") + ActRules::light_op(act);
        case ActKind::Destructible:
            return act == ActRules::destruct_ramp ? "destructible (ramp)"
                                                  : "destructible (stage)";
        case ActKind::Demolish:
            return "demolish";
        case ActKind::Hint:
            return "hint " + number(rule.p6 + 1);
        case ActKind::Objective:
            return "objective M" + number(rule.p6 + 1);
        case ActKind::Fail:
            return "mission fails";
        case ActKind::Relay:
            return "counter relay";
        case ActKind::Mover:
            return mover_text(act);
        case ActKind::Water:
            return rule.p4 == 0  ? std::string("water to own Y")
                   : rule.p4 < 0 ? "water up " + number(-rule.p4)
                                 : "water down " + number(rule.p4);
        case ActKind::SoundCue:
            return "sound " + number(rule.p4);
        case ActKind::SoundLoop:
            return "sound loop";
        case ActKind::Voice:
            return "voice";
        case ActKind::ProxGate:
            return "use gate";
        case ActKind::Exit:
            return "exit";
        case ActKind::ProxChain:
            return "proximity " + number(rule.p4);
        case ActKind::Spawn:
            return "spawn";
        case ActKind::Pickup:
            return "pickup";
        case ActKind::Inert:
            return "inert";
        default:
            return "undecoded";
    }
}

const std::vector<int>& TriggerChains::known_acts() {
    static const std::vector<int> acts = [] {
        std::vector<int> list;
        for (int act = 0; act < 256; ++act) {
            if (act == 0 || ActRules::rule(act).kind != ActKind::Undecoded) {
                list.push_back(act);
            }
        }
        return list;
    }();
    return acts;
}

LinkFamily TriggerChains::family(int act) {
    return act_family(act);
}

std::array<float, 4> TriggerChains::colour(LinkFamily family) {
    switch (family) {
        case LinkFamily::Trigger:
            return {1.0f, 0.9f, 0.2f, 1.0f};
        case LinkFamily::Mover:
            return {0.3f, 0.6f, 1.0f, 1.0f};
        case LinkFamily::Light:
            return {1.0f, 0.55f, 0.15f, 1.0f};
        case LinkFamily::Exit:
            return {1.0f, 0.3f, 1.0f, 1.0f};
        case LinkFamily::Mission:
            return {0.3f, 1.0f, 0.4f, 1.0f};
        case LinkFamily::Destruction:
            return {1.0f, 0.25f, 0.25f, 1.0f};
        case LinkFamily::Sound:
            return {0.3f, 1.0f, 1.0f, 1.0f};
        default:
            return {0.75f, 0.75f, 0.75f, 1.0f};
    }
}

int TriggerChains::next_of(const MapFile& map, const MapEntity& entity) {
    return entity.link_next > 0 && entity.link_next != entity.file_offset &&
                   map.try_get_entity_at(entity.link_next) != nullptr
               ? entity.link_next
               : -1;
}

std::vector<int> TriggerChains::incoming(const MapFile& map, int key) {
    std::vector<int> list;
    for (const MapEntity& e : map.entities()) {
        if (e.file_offset != key && e.link_next == key) {
            list.push_back(e.file_offset);
        }
    }
    return list;
}

std::vector<int> TriggerChains::chain(const MapFile& map, int key, int& at) {
    at = -1;
    if (map.try_get_entity_at(key) == nullptr) {
        return {};
    }

    std::vector<int> back;
    std::set<int> seen{key};
    for (int k = key;;) {
        const std::vector<int> into = incoming(map, k);
        if (into.empty() || !seen.insert(into.front()).second) {
            break;
        }
        back.push_back(into.front());
        k = into.front();
    }

    std::reverse(back.begin(), back.end());
    std::vector<int> list = back;
    list.push_back(key);
    at = static_cast<int>(back.size());
    for (int k = key;;) {
        const MapEntity* e = map.try_get_entity_at(k);
        if (e == nullptr) {
            break;
        }
        const int n = next_of(map, *e);
        if (n < 0 || !seen.insert(n).second) {
            break;
        }
        list.push_back(n);
        k = n;
    }
    return list;
}

std::vector<TriggerChains::Link> TriggerChains::links(const MapFile& map) {
    std::vector<Link> list;
    for (const MapEntity& e : map.entities()) {
        const int n = next_of(map, e);
        if (n >= 0) {
            list.push_back(Link{e.file_offset, n,
                                family(e.marker_type >= 0 ? 0 : e.act_type)});
        }
    }
    return list;
}

std::string TriggerChains::label(const MapFile& map, const MapEntity& entity) {
    // The outliner's own label (EditorWorld::label) lives in editor_world.h;
    // this is its text for a record: name or marker and key.
    std::string base;
    if (entity.marker_type >= 0) {
        if (entity.marker_type == 2 && entity.enemy_type >= 0) {
            base = "robot type " + number(entity.enemy_type) + "  @" +
                   number(entity.file_offset);
        } else {
            base = "marker " + number(entity.marker_type) + "  @" +
                   number(entity.file_offset);
        }
    } else {
        base = map.entity_name(entity) + "  @" + number(entity.file_offset);
    }
    return entity.marker_type >= 0 ? base
                                   : base + "  " + act_name(entity.act_type);
}

void TriggerChains::arrow(std::vector<retroeng::Vec3>& into, retroeng::Vec3 a,
                          retroeng::Vec3 b, float head) {
    const retroeng::Vec3 d = b - a;
    const float length = d.length();
    if (length < 1e-3f) {
        return;
    }
    into.push_back(a);
    into.push_back(b);
    const retroeng::Vec3 dir = d / length;
    retroeng::Vec3 side = retroeng::cross(dir, retroeng::Vec3{0, 1, 0});
    if (side.length_squared() < 1e-6f) {
        side = retroeng::Vec3{1, 0, 0};
    }
    side = side.normalized();
    const float h = std::min(head, length / 3.0f);
    for (const float sign : {1.0f, -1.0f}) {
        into.push_back(b);
        into.push_back(b - dir * h + side * (h * 0.5f * sign));
    }
}

}  // namespace skynet::editor
