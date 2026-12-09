#pragma once

// A RetroEng draw set and what its items were last told, so a frame records
// an edit only where something changed:
//
//   add(item) once -> id        made on any thread, kept between frames
//   each frame: show / place / frame / caster / shade / billboard(id, value)
//               (an edit only when the value differs from the last one)
//   draw()      where the immediate loop drew: the visible items, in add order
//
// Items added in the order a loop drew them, and draw() where it ran, give
// the loop's draws (draw_set.h).

#include <optional>
#include <vector>

#include "retroeng/core/math.h"
#include "retroeng/render/draw_set.h"
#include "retroeng/render/material.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet {

class ModelMesh;

/// Items added one after another (a mesh's parts): the first id and how
/// many; none when empty.
struct ItemRun {
    int first = 0;
    int count = 0;

    bool operator==(const ItemRun& other) const {
        return first == other.first && count == other.count;
    }
    bool operator!=(const ItemRun& other) const { return !(*this == other); }
};

class KeptSet {
public:
    using Caster = retroeng::render::Caster;
    using Shown = retroeng::render::Shown;

    KeptSet() = default;
    KeptSet(retroeng::render::Renderer& renderer,
            retroeng::render::SetKind kind);

    /// Adds an item or a billboard at the end; its id (0, 1, ...). A set gone
    /// with its scope is made again (its earlier items gone too).
    int add(const retroeng::render::Item& item);
    int add(const retroeng::render::Billboard& billboard);

    /// Every part of `mesh` placed by `world`, in its order (texture frame 0).
    ItemRun add(const ModelMesh& mesh, const retroeng::Mat4& world,
                Shown shown = Shown::Visible);

    /// The items added.
    int size() const { return static_cast<int>(items_.size()); }

    void show(int id, Shown shown);
    void show(ItemRun run, Shown shown);
    void place(int id, const retroeng::Mat4& world);
    void place(ItemRun run, const retroeng::Mat4& world);
    void frame(int id, int frame);
    void caster(int id, Caster caster);
    void shade(int id, std::optional<int> shade);
    void billboard(int id, const retroeng::Vec3& centre,
                   const retroeng::Vec2& size);

    /// Every texture frame of the items on `clock` (Item::clock).
    void clock(int clock, int frame);

    /// Queues the visible items here.
    void draw();

    /// Removes every item (ids start from 0 again).
    void clear();

private:
    struct Kept {
        retroeng::render::ItemHandle handle;
        Shown shown = Shown::Visible;
        int frame = 0;
        retroeng::Mat4 world = retroeng::Mat4::identity();
        Caster caster = Caster::Dynamic;
        std::optional<int> shade;
        retroeng::Vec3 centre;
        retroeng::Vec2 size;
    };

    /// The set, made again when its scope released it.
    void renew();

    retroeng::render::Renderer* renderer_ = nullptr;
    retroeng::render::SetKind kind_ = retroeng::render::SetKind::Meshes;
    retroeng::render::DrawSetHandle set_;
    std::vector<Kept> items_;
    /// The clocks' last frames, by clock number.
    std::vector<int> clocks_;
};

}  // namespace skynet
