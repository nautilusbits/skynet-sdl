#pragma once

// One frame's answer from a CellPvs: is a thing at a point drawn for this
// eye?
//
//   eye --cell_at--> E --row--> V (cells E may see)
//   Sight:  drawn = V
//   Shadow: drawn = V + the cells within shadow_cells of a cell of V that
//           it sees (a short shadow cast round a corner may fall into view)
//
// Always drawn: no PVS, an eye or a point in no cell, a point within `near`
// of the eye.

#include <cstdint>
#include <memory>
#include <vector>

#include "retroeng/core/math.h"

namespace skynet::visibility {

class CellPvs;

/// How far the drawn set reaches from the eye's cell.
enum class PvsReach {
    /// The cells the eye may see (no shadows drawn).
    Sight,
    /// Those and the cells they see close by: shadows thrown into view.
    Shadow,
};

class PvsView {
public:
    /// Nearer the eye than this a thing is always drawn.
    static constexpr float near = 768.0f;
    /// Shadow: how many cells round a seen cell its sight still counts
    /// (2 drew 4 more robots rooms away from MAP.214's corridor).
    static constexpr int shadow_cells = 1;

    /// Sets the eye for the frame; null `pvs`: everything drawn.
    void look(std::shared_ptr<const CellPvs> pvs, const retroeng::Vec3& eye,
              PvsReach reach);

    /// Whether a thing at `at` is drawn this frame.
    bool draws(const retroeng::Vec3& at) const;

private:
    std::shared_ptr<const CellPvs> pvs_;
    retroeng::Vec3 eye_;
    /// The cell and reach drawn_ was made for (CellPvs::none: all drawn).
    int eye_cell_ = -1;
    PvsReach reach_ = PvsReach::Sight;
    std::vector<std::uint64_t> drawn_;
};

}  // namespace skynet::visibility
