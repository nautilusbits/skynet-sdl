#pragma once

// Port of SkyNet.Game/Menu/DefaultGpu.cs: the backend the game and the editor
// ask for without --gpu.

#include "retroeng/platform/display.h"
#include "retroeng/render/gpu_backend.h"

namespace skynet::menu {

/// Vulkan on Windows (the engine falls back to Direct3D 12 when there is
/// none), SDL's choice elsewhere.
constexpr retroeng::render::GpuBackend default_gpu(retroeng::platform::Os os) {
    return os == retroeng::platform::Os::Windows
               ? retroeng::render::GpuBackend::Vulkan
               : retroeng::render::GpuBackend::Auto;
}

}  // namespace skynet::menu
