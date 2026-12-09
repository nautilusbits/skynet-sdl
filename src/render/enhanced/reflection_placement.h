#pragma once
// Port of SkyNet.Game/Enhanced/ReflectionPlacement.cs: where a map's
// reflection probes go (ProbeCapture): over the floors the player walks.
//
//   block.world triangles facing up (floors, roofs, platforms) -> weighted
//     k-means of their centres (height counted level_weight times: storeys
//     apart), k from their area: interiors one a room's floor (room_area),
//     outdoors one or two over the built area -> a cluster's floors' box =
//     the probe's influence and room, from its lowest floor to the lowest
//     ceiling over its probe
//   probe = an eye over the floor nearest the cluster's centre of floor area
//     (never in the void)
//   +-----------+------+
//   |  room A   |  B   |   A: influence box = A's floors x floor..ceiling,
//   |     *     |  *   |      probe over A's central floor
//   +-----------+------+
//
// Deterministic: the seeds are the largest floor, then the floor farthest
// from the seeds so far.

#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/reflection_probe.h"
#include "render/enhanced/irradiance_scene.h"

namespace skynet::baking {
class MapBlock;
struct BlockBucket;
}  // namespace skynet::baking

namespace skynet::enhanced {

/// Whether a map is outdoors (one or two probes over the built area).
enum class ProbeSite { Interior, Outdoor };

class ReflectionPlacement {
public:
    /// Probes a map gets at most (Reflections::max_probes).
    static constexpr int max_probes = retroeng::render::Reflections::max_probes;
    /// Outdoors: one probe, two over a built area wider than outdoor_split.
    static constexpr int max_outdoor_probes = 2;
    /// Interiors: one probe per this much floor (units^2: a room about 1000 u
    /// across).
    static constexpr float room_area = 1000.0f * 1000.0f;
    /// Outdoors: a built area wider than this (units) gets two probes.
    static constexpr float outdoor_split = 6000.0f;
    /// A face is a floor when its normal's y is above this (about 25 degrees
    /// of slope).
    static constexpr float floor_normal_y = 0.9f;
    /// The soldier's eye over the floor (units): the probe sees the room as he
    /// does.
    static constexpr float eye_height = 75.0f;
    /// A room's height when nothing is found over its floor (outdoors: the air
    /// kept).
    static constexpr float default_height = 400.0f;
    /// The influence box grown round the floors (units): the walls' foot, the
    /// room's edge.
    static constexpr float interior_margin = 32.0f;
    /// Outdoors: the box grown round the built area (units), as the irradiance
    /// bake's.
    static constexpr float outdoor_margin = IrradianceScene::outdoor_margin;
    /// The capture's side (texels) and near plane (units).
    static constexpr int size = 128;
    static constexpr float near = 4.0f;
    /// Height counts this many times plan distance in the clustering: a floor
    /// 100 u up or down is as far as one 400 u across (storeys and pits are
    /// rooms of their own).
    static constexpr float level_weight = 4.0f;

    /// One upward or downward face: its centre, area and corners' box.
    struct Face {
        Vec3 centre;
        float area = 0.0f;
        Vec3 min;
        Vec3 max;
    };

    /// The faces turned up (floors) and down (ceilings), by their drawn side.
    struct Faces {
        std::vector<Face> floors;
        std::vector<Face> ceilings;
    };

    /// The probes of a map's static block; none when it has no floor.
    static std::vector<retroeng::render::ProbeCapture> of(
        const baking::MapBlock& block, ProbeSite site, float far);

    /// The probes over `floors`, their rooms closed by `ceilings`.
    static std::vector<retroeng::render::ProbeCapture> place(
        const std::vector<Face>& floors, const std::vector<Face>& ceilings,
        ProbeSite site, float far);

    /// How many probes the floors get: by floor area indoors, by width
    /// outdoors.
    static int count(const std::vector<Face>& floors, ProbeSite site);

    /// The block's faces turned up (floors) and down (ceilings).
    static Faces faces(const std::vector<baking::BlockBucket>& world);
};

}  // namespace skynet::enhanced
