#pragma once

// Port of the option enums in SkyNet.Game/Menu/MenuSettings.cs: the window,
// SURFACE RELIEF, PARTICLES and RENDER DETAIL levels. (Look, the picture, is in
// core/look.h.)

namespace skynet {

/// The window: a window, borderless or fullscreen.
enum class WindowMode { Windowed, Borderless, Fullscreen };

/// ENHANCED OPTIONS' SURFACE RELIEF.
enum class ReliefLevel { Off, Low, Medium, High };

/// ENHANCED OPTIONS' PARTICLES: off, the game's few or its many.
enum class ParticleLevel { Off, Low, High };

/// RENDER DETAIL (SKYNET.EXE v1.01 table 0x61a00): the far clip and where the
/// depth cue starts.
enum class Detail { Low, Medium, High };

}  // namespace skynet
