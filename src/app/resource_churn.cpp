// Port of SkyNet.App/ResourceChurn.cs.

#include "app/resource_churn.h"

#include <chrono>
#include <cstring>
#include <string>
#include <utility>

#include "retroeng/core/log.h"
#include "retroeng/core/thread_stack.h"
#include "retroeng/render/renderer.h"
#include "retroeng/render/vertex.h"

namespace skynet::app {
namespace {

using retroeng::Vec2;
using retroeng::Vec3;
using retroeng::Vec4;
using retroeng::render::Material;
using retroeng::render::MeshHandle;
using retroeng::render::RenderState;
using retroeng::render::Renderer;
using retroeng::render::Vertex;

}  // namespace

ResourceChurn::ResourceChurn(Renderer& renderer)
    : renderer_(renderer),
      material_(Material::flat(Vec4{1.0f, 1.0f, 1.0f, 1.0f},
                               RenderState::overlay())) {
    thread_ = std::thread([this] { run(); });
}

std::unique_ptr<ResourceChurn> ResourceChurn::start(Renderer& renderer) {
    return std::unique_ptr<ResourceChurn>(new ResourceChurn(renderer));
}

void ResourceChurn::draw() {
    MeshHandle mesh;
    {
        const std::lock_guard<std::mutex> lock(publish_mutex_);
        mesh = published_;
    }

    // Its meshes join the open scope: a map exit's release takes the newest
    // with the level.
    if (!mesh.is_none() && renderer_.exists(mesh)) {
        renderer_.draw(mesh, 0, 3, material_);
    }

    frames_.fetch_add(1);
    {
        const std::lock_guard<std::mutex> lock(wake_mutex_);
        frame_ = true;
    }
    wake_.notify_one();
}

void ResourceChurn::run() {
    retroeng::keep_crash_stack();
    const std::vector<Vertex> point(3);
    // Meshes published and main's frame count then, the oldest first.
    std::vector<std::pair<MeshHandle, long long>> published;
    try {
        while (true) {
            {
                std::unique_lock<std::mutex> lock(wake_mutex_);
                wake_.wait(lock, [this] { return frame_ || stop_; });
                if (stop_) {
                    break;
                }
                frame_ = false;
            }

            // Made, resized and destroyed within the round: textures, a
            // dynamic mesh.
            const std::uint8_t index_pixels[4] = {};
            const retroeng::render::TextureHandle texture =
                renderer_.create_index_texture(2, 2, index_pixels, 4);
            const std::uint8_t rgba[16] = {};
            renderer_.update_texture(texture, 4, 4, rgba, 16);
            const std::uint8_t palette_pixels[palette_bytes] = {};
            const retroeng::render::TextureHandle palette =
                renderer_.create_palette(palette_pixels, palette_bytes);
            const MeshHandle dynamic = renderer_.create_dynamic_mesh(3);
            renderer_.update_mesh(dynamic, point.data(), point.size());
            renderer_.destroy(texture);
            renderer_.destroy(palette);
            renderer_.destroy(dynamic);

            // A mesh main draws: the one before destroyed once main records
            // its successor.
            const MeshHandle mesh =
                renderer_.create_mesh(point.data(), point.size());
            {
                const std::lock_guard<std::mutex> lock(publish_mutex_);
                published_ = mesh;
            }

            published.emplace_back(mesh, frames_.load());
            while (published.size() > 1 &&
                   frames_.load() >= published[1].second + drawn_frames) {
                renderer_.destroy(published.front().first);
                published.erase(published.begin());
            }

            ++rounds_;
        }
    } catch (const std::exception& error) {
        retroeng::Log::error("Churn", std::string("the worker stopped: ") +
                                           error.what());
    }
}

ResourceChurn::~ResourceChurn() {
    {
        const std::lock_guard<std::mutex> lock(wake_mutex_);
        stop_ = true;
    }
    wake_.notify_one();
    if (thread_.joinable()) {
        thread_.join();
    }
    retroeng::Log::info("Churn",
                        std::to_string(rounds_) + " rounds; " +
                            std::to_string(renderer_.texture_count()) +
                            " textures, " +
                            std::to_string(renderer_.mesh_count()) +
                            " meshes live");
}

}  // namespace skynet::app
