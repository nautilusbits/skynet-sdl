#pragma once

// How the 3D view draws the level's solids (View > Look): as the look textures
// them, or FLAT for blocking out a level.

namespace skynet::editor {

/// Textured: as ORIGINAL or ENHANCED draws them. Flat: untextured, plainly
/// shaded (FlatLevel), over the ORIGINAL look.
enum class Surfaces { Textured, Flat };

}  // namespace skynet::editor
