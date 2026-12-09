#include "render/kept_set.h"

#include <cstddef>

#include "retroeng/render/renderer.h"
#include "assets/model_mesh.h"

namespace skynet {

namespace {

/// A clock never set: its first frame is always recorded.
constexpr int no_frame = -1;

}  // namespace

KeptSet::KeptSet(retroeng::render::Renderer& renderer,
                 retroeng::render::SetKind kind)
    : renderer_(&renderer), kind_(kind), set_(renderer.create_set(kind)) {}

void KeptSet::renew() {
    set_ = renderer_->create_set(kind_);
    items_.clear();
    clocks_.clear();
}

int KeptSet::add(const retroeng::render::Item& item) {
    retroeng::render::ItemHandle handle = renderer_->add(set_, item);
    if (handle.is_none()) {
        renew();
        handle = renderer_->add(set_, item);
    }

    Kept kept;
    kept.handle = handle;
    kept.shown = item.shown;
    kept.frame = item.frame;
    kept.world = item.world;
    kept.caster = item.material.caster;
    kept.shade = item.material.shade;
    items_.push_back(kept);
    return size() - 1;
}

int KeptSet::add(const retroeng::render::Billboard& billboard) {
    retroeng::render::ItemHandle handle = renderer_->add(set_, billboard);
    if (handle.is_none()) {
        renew();
        handle = renderer_->add(set_, billboard);
    }

    Kept kept;
    kept.handle = handle;
    kept.shown = billboard.shown;
    kept.frame = billboard.frame;
    kept.caster = billboard.material.caster;
    kept.shade = billboard.material.shade;
    kept.centre = billboard.centre;
    kept.size = billboard.size;
    items_.push_back(kept);
    return size() - 1;
}

ItemRun KeptSet::add(const ModelMesh& mesh, const retroeng::Mat4& world,
                     Shown shown) {
    ItemRun run{size(), 0};
    for (const ModelMesh::Part& part : mesh.parts()) {
        retroeng::render::Item item = mesh.item(part, 0, world);
        item.shown = shown;
        const int id = add(item);
        // A set made again (its scope released) starts the run anew.
        if (id < run.first) {
            run = ItemRun{id, 0};
        }
        ++run.count;
    }
    return run;
}

void KeptSet::show(ItemRun run, Shown shown) {
    for (int i = 0; i < run.count; ++i) {
        show(run.first + i, shown);
    }
}

void KeptSet::place(ItemRun run, const retroeng::Mat4& world) {
    for (int i = 0; i < run.count; ++i) {
        place(run.first + i, world);
    }
}

void KeptSet::show(int id, Shown shown) {
    Kept& kept = items_[static_cast<std::size_t>(id)];
    if (kept.shown == shown) {
        return;
    }

    kept.shown = shown;
    renderer_->show(kept.handle, shown);
}

void KeptSet::place(int id, const retroeng::Mat4& world) {
    Kept& kept = items_[static_cast<std::size_t>(id)];
    if (kept.world == world) {
        return;
    }

    kept.world = world;
    renderer_->set_world(kept.handle, world);
}

void KeptSet::frame(int id, int frame) {
    Kept& kept = items_[static_cast<std::size_t>(id)];
    if (kept.frame == frame) {
        return;
    }

    kept.frame = frame;
    renderer_->set_frame(kept.handle, frame);
}

void KeptSet::caster(int id, Caster caster) {
    Kept& kept = items_[static_cast<std::size_t>(id)];
    if (kept.caster == caster) {
        return;
    }

    kept.caster = caster;
    renderer_->set_caster(kept.handle, caster);
}

void KeptSet::shade(int id, std::optional<int> shade) {
    Kept& kept = items_[static_cast<std::size_t>(id)];
    if (kept.shade == shade) {
        return;
    }

    kept.shade = shade;
    renderer_->set_shade(kept.handle, shade);
}

void KeptSet::billboard(int id, const retroeng::Vec3& centre,
                        const retroeng::Vec2& size) {
    Kept& kept = items_[static_cast<std::size_t>(id)];
    if (kept.centre == centre && kept.size == size) {
        return;
    }

    kept.centre = centre;
    kept.size = size;
    renderer_->set_billboard(kept.handle, centre, size);
}

void KeptSet::clock(int clock, int frame) {
    const auto at = static_cast<std::size_t>(clock);
    if (clocks_.size() <= at) {
        clocks_.resize(at + 1, no_frame);
    }
    if (clocks_[at] == frame) {
        return;
    }

    clocks_[at] = frame;
    renderer_->set_clock(set_, clock, frame);
}

void KeptSet::draw() {
    if (renderer_ != nullptr && !items_.empty()) {
        renderer_->draw(set_);
    }
}

void KeptSet::clear() {
    if (renderer_ != nullptr) {
        renderer_->clear(set_);
    }
    items_.clear();
    clocks_.clear();
}

}  // namespace skynet
