#pragma once

// The enhanced look's seam weld (#101): props that should meet but miss by a
// unit or two. Future Shock's MAP.035 sewer has a pipe junction whose end
// ring is up to 1.75 wider than the pipe it meets; DOS shows the sky through
// the slit too, so ORIGINAL keeps it and only ENHANCED closes it.
//
// Only open edges take part (an edge one triangle uses): two open edges whose
// ends each lie within `reach` of the other's, running the opposite way (the
// two sides of one surface, as a joint wound alike meets) form a seam. Their
// corners move to their middle, every corner at that place with them, so
// each prop stays closed.
//
//      ring  a ----------- b          a,c -> (a+c)/2
//      pipe  d ----------- c          b,d -> (b+d)/2
//
// The input is never changed: the DOS world mesh stays as baked.

#include <vector>

#include "world/baking/map_block.h"

namespace skynet::enhanced {

class SeamWeld {
public:
    /// The farthest two open corners are apart and still welded, world units.
    static constexpr float reach = 2.0f;

    struct Result {
        /// The buckets with the seams closed (a copy).
        std::vector<baking::BlockBucket> buckets;
        /// The corner places moved.
        int moved = 0;
    };

    /// `buckets` with their seams closed.
    static Result weld(const std::vector<baking::BlockBucket>& buckets);
};

}  // namespace skynet::enhanced
