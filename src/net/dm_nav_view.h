#pragma once

// Console `navmesh on`: the bots' mesh and paths drawn.

#include <memory>
#include <string>
#include <vector>

#include "net/dm_frame.h"
#include "retroeng/render/material.h"
#include "world/navigation/nav_mesh.h"

namespace skynet::net {

class DmBots;

class DmNavView {
public:
    bool shown = false;

    /// The bots' mesh and paths into `frame` while shown (the host's bots only;
    /// null: none here).
    void capture(DmFrame& frame, const DmBots* bots);
    /// "navmesh: on (the bots' mesh and paths)".
    std::string status(const DmBots* bots) const;

private:
    /// The mesh the outline was made for, and its lines (a new object per
    /// mesh: frames still drawing keep the old one).
    const navigation::NavMesh* outline_for_ = nullptr;
    std::shared_ptr<const std::vector<retroeng::render::Vertex>> outline_;
};

}  // namespace skynet::net
