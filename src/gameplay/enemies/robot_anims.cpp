#include "gameplay/enemies/robot_anims.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <queue>
#include <set>
#include <string>
#include <vector>

namespace skynet::enemies {

// A walker's (state 7) looping block is its walk cycle. No block is a death:
// a robot explodes.
std::string RobotAnims::role_of(const formats::AisAnimBlock& block, int state) {
    if ((block.flags & formats::AisAnimBlock::firing_pose) != 0) {
        return "fire";
    }
    if ((block.flags & formats::AisAnimBlock::loop) != 0) {
        return state == walker_state ? "walk" : "loop";
    }
    if ((block.flags & formats::AisAnimBlock::one_shot) != 0) {
        return "once";
    }
    return "pose";
}

std::vector<RobotAnim> RobotAnims::of(const formats::AisData& ais,
                                      const formats::EnemyType* type) {
    std::vector<RobotAnim> anims;
    if (!type || !type->script_va) {
        return anims;
    }

    std::set<std::uint32_t> seen;
    std::map<std::string, int> counts;
    std::queue<std::uint32_t> todo;
    todo.push(*type->script_va);
    while (!todo.empty()) {
        const std::uint32_t pc = todo.front();
        todo.pop();
        if (!seen.insert(pc).second) {
            continue;
        }
        const auto op_at = ais.ops().find(pc);
        if (op_at == ais.ops().end() ||
            op_at->second.kind == formats::AisOpKind::End) {
            continue;
        }

        const formats::AisOp& op = op_at->second;
        if (op.kind == formats::AisOpKind::Goto ||
            op.kind == formats::AisOpKind::If) {
            todo.push(op.target);
        }
        if (op.kind != formats::AisOpKind::Goto) {
            todo.push(op.next());
        }

        if (op.kind != formats::AisOpKind::Anim) {
            continue;
        }
        const auto block_at = ais.anims().find(op.anim_va);
        if (block_at == ais.anims().end()) {
            continue;
        }
        const formats::AisAnimBlock& block = block_at->second;
        const bool known = std::any_of(
            anims.begin(), anims.end(), [&block](const RobotAnim& anim) {
                return anim.block.va == block.va;
            });
        if (known) {
            continue;
        }

        const std::string role = role_of(block, type->state);
        counts[role] += 1;
        anims.push_back(RobotAnim{role, block});
    }

    // A role that appears more than once is numbered in order: "loop 1",
    // "loop 2".
    std::map<std::string, int> numbered;
    for (RobotAnim& anim : anims) {
        if (counts[anim.name] != 1) {
            anim.name = anim.name + " " + std::to_string(++numbered[anim.name]);
        }
    }
    return anims;
}

}  // namespace skynet::enemies
