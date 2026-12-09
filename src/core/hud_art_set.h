#pragma once

namespace skynet {

/// Which art the HUD draws: the 320 x 200 set (MDMDIMGS.BSA) or the 640 x 480
/// one (MDMDHRES.BSA, falling back to the low set per image). Both fill the
/// same 320 x 40 layout.
enum class HudArtSet { LowRes, HiRes };

}  // namespace skynet
