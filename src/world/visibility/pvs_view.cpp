// One frame's drawn cells (see pvs_view.h).

#include "world/visibility/pvs_view.h"

#include <cstddef>
#include <utility>

#include "world/visibility/cell_pvs.h"

namespace skynet::visibility {

namespace {

constexpr int bits_per_word = 64;

}  // namespace

void PvsView::look(std::shared_ptr<const CellPvs> pvs,
                   const retroeng::Vec3& eye, PvsReach reach) {
    eye_ = eye;
    const int cell = pvs ? pvs->cell_at(eye) : CellPvs::none;
    if (cell == CellPvs::none) {
        pvs_.reset();
        eye_cell_ = CellPvs::none;
        return;
    }

    // The set holds while the eye stays in its cell.
    if (pvs == pvs_ && cell == eye_cell_ && reach == reach_) {
        return;
    }
    pvs_ = std::move(pvs);
    eye_cell_ = cell;
    reach_ = reach;

    const std::size_t words = static_cast<std::size_t>(pvs_->words());
    drawn_.assign(words, 0);
    pvs_->add_row(cell, drawn_);
    if (reach == PvsReach::Sight) {
        return;
    }

    // A short second hop: what each seen cell sees round it, not its whole
    // row (in a small interior that reached nearly every room).
    const std::vector<std::uint64_t> seen = drawn_;
    for (int c = 0; c < pvs_->count(); ++c) {
        const std::uint64_t word = seen[static_cast<std::size_t>(c / bits_per_word)];
        if (((word >> (c % bits_per_word)) & 1u) != 0) {
            pvs_->add_near(c, shadow_cells, drawn_);
        }
    }
}

bool PvsView::draws(const retroeng::Vec3& at) const {
    if (!pvs_) {
        return true;
    }
    if ((at - eye_).length() < near) {
        return true;
    }

    const int cell = pvs_->cell_at(at);
    if (cell == CellPvs::none) {
        return true;
    }
    const std::uint64_t word = drawn_[static_cast<std::size_t>(cell / bits_per_word)];
    return ((word >> (cell % bits_per_word)) & 1u) != 0;
}

}  // namespace skynet::visibility
