#pragma once

// Port of SkyNet.App/ResourceChurn.cs: --churn's worker thread makes, updates
// and destroys textures and meshes once per frame while main presents (the
// renderer's off-main resource path). Main draws the worker's newest mesh (a
// point: nothing shows); the worker destroys a mesh only once main has stopped
// recording it, so a clean run reports no stale draws.
//
//   worker: create -> update -> destroy -> publish mesh -> wait for main's frame
//   main:   draw(published) -> frame count -> present (runs the worker's work)
//
// The renderer's root scope outlives the worker, as in C#; the meshes join the
// open scope, so a map exit's release takes the newest with the level.

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "retroeng/render/handles.h"
#include "retroeng/render/material.h"

namespace retroeng::render {
class Renderer;
}

namespace skynet::app {

class ResourceChurn {
public:
    /// Starts the worker (options.churn).
    static std::unique_ptr<ResourceChurn> start(
        retroeng::render::Renderer& renderer);

    ~ResourceChurn();
    ResourceChurn(const ResourceChurn&) = delete;
    ResourceChurn& operator=(const ResourceChurn&) = delete;

    /// Main, each frame before present: the worker's newest mesh drawn, the
    /// worker woken.
    void draw();

private:
    /// Main's frames after a mesh is replaced before the worker destroys it:
    /// one may still record it, the next draws its successor.
    static constexpr int drawn_frames = 2;
    static constexpr int palette_bytes = 256 * 4;

    explicit ResourceChurn(retroeng::render::Renderer& renderer);

    void run();

    retroeng::render::Renderer& renderer_;
    std::thread thread_;
    std::mutex wake_mutex_;
    std::condition_variable wake_;
    bool frame_ = false;
    bool stop_ = false;
    const retroeng::render::Material material_;
    std::mutex publish_mutex_;
    retroeng::render::MeshHandle published_;
    std::atomic<long long> frames_{0};
    int rounds_ = 0;
};

}  // namespace skynet::app
