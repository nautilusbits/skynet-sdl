#pragma once

// Port of SkyNet.Game/Mods/KeptSurfaces.cs: a mod's surfaces kept on the GPU
// across maps. The engine makes a colour texture (its layers and mips) per
// index texture and palette, and a map's scope destroys them with the map, so
// a model on every map (a pickup, a robot, the gun in hand) or a map entered
// again (an interior and back) would make them all again. These index textures
// and the palette are made outside the map's scope (before_map(), between the
// old map's release and the new one's mark), each given one surface's colours
// on first use; the current map's and the last one's stay, the rest within
// unused_budget.
//
//   release(map) -> before_map() (spares) -> mark -> build: texture(surface)
//                                              per part, kept: already made
//   ... -> trim() (the budget)
//
// One per game context, handed to the drawers that build a mod's meshes;
// without one a surface gets an index texture of the map's scope, as before.
//
// One deviation from the C# port: its surfaces make their pixels on first use
// and let them go once on the GPU (ReplacementSurface.ReleasePixels), so a kept
// surface costs only its colour texture. This port decodes a surface's pixels
// when its model is read and keeps them for the mod's lifetime, so a kept
// surface reuses its colour texture but the CPU copy stays.

#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "retroeng/core/use_lru.h"
#include "retroeng/render/handles.h"
#include "core/options.h"

namespace retroeng {
class VirtualFileSystem;
}  // namespace retroeng

namespace retroeng::render {
class Renderer;
}  // namespace retroeng::render

namespace skynet::mods {

struct ReplacementSurface;

class KeptSurfaces {
public:
    /// GPU bytes of kept surfaces neither the current map nor the last one
    /// use.
    static constexpr long long unused_budget = 1LL << 30;

    /// Index textures made ahead for the next map's new surfaces.
    static constexpr int spares = 512;

    /// The index texture standing for a colour texture: 4 x 4, as
    /// ReplacementMesh makes them.
    static constexpr int index_side = 4;

    /// `renderer` null: handles are made without a GPU (tests, as
    /// TextureStore).
    KeptSurfaces(retroeng::render::Renderer* renderer,
                 retroeng::render::TextureHandle palette);

    /// The palette the kept surfaces' materials name (outlives the maps).
    retroeng::render::TextureHandle palette() const { return palette_; }

    /// A map is about to be built: call after the old map's release and before
    /// the new map's mark (the spare index textures must outlive the map).
    void before_map();

    /// The map is built: frees the surfaces it does not use beyond the budget.
    void trim();

    /// Whether `surface`'s colour texture is kept.
    bool holds(const ReplacementSurface& surface) const;

    /// The index texture standing for `surface`'s colours (kept, made from a
    /// spare on first use); nullopt when no spare is left (the caller makes one
    /// in the map's scope).
    std::optional<retroeng::render::TextureHandle> texture(
        const ReplacementSurface& surface);

    /// Bytes of everything kept.
    long long bytes() const { return budget_.bytes(); }

    /// Surfaces kept.
    int count() const { return static_cast<int>(budget_.count()); }

    /// Index textures left for the next map's new surfaces.
    int spare_count() const { return static_cast<int>(spare_.size()); }

private:
    /// DETAIL changed or the mods were mounted again: every kept colour
    /// texture goes (made again on use).
    void drop();

    /// What stays: the current map's and the last one's surfaces, the rest
    /// within unused_budget, least recently used freed first.
    static constexpr retroeng::Budget kept_rule{
        retroeng::Pressure::Own, retroeng::Counts::Unprotected, unused_budget,
        1, retroeng::Keep::CurrentAndPrevious};

    retroeng::render::Renderer* renderer_ = nullptr;
    retroeng::render::TextureHandle palette_;
    /// The DETAIL the kept colour textures were made at.
    Detail detail_ = Detail::High;
    /// The mods the kept surfaces came from: keys are surface addresses, so a
    /// new mount's surface may reuse a freed one's (wrong texture).
    std::weak_ptr<retroeng::VirtualFileSystem> files_;
    retroeng::UseLru<const ReplacementSurface*> budget_{kept_rule};
    /// Each kept surface's index texture and its colour texture's GPU bytes.
    std::map<const ReplacementSurface*,
             std::pair<retroeng::render::TextureHandle, long long>>
        textures_;
    std::vector<retroeng::render::TextureHandle> spare_;
    /// Handles made without a renderer (tests): the index the next one takes.
    int synthetic_ = 0;
};

}  // namespace skynet::mods
