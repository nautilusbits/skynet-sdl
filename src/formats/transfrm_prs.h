#pragma once

// Port of SkyNet.Formats/TransfrmPrs.cs: TRANSFRM.PRS, the destructible
// "transform" objects' mesh and damage stages.

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "formats/bytes.h"

namespace skynet::formats {

/// One TRANSFRM.PRS section: a destructible's mesh and its damage stages
/// (frames[0] = intact).
struct TransformObject {
    std::string name;
    std::string type;
    std::vector<std::string> frames;
};

/// TRANSFRM.PRS (in MDMDBRIF.BSA): the destructible "transform" objects,
/// ported from the Godot port's transfrm_prs.gd. Sections [objectN] hold name,
/// type, frames and frame0.. keys; keys are matched lower-case, names and
/// frames are lower-cased, frames are kept in file order (the frames count is
/// not used). A section is kept only when it has a name and more than one
/// frame; a later section with the same name replaces an earlier one.
class TransfrmPrs {
public:
    static TransfrmPrs parse(ByteSpan bytes);

    /// Lower-case intact mesh name -> its object.
    const std::unordered_map<std::string, TransformObject>& objects() const {
        return objects_;
    }

    /// The damage stages of a mesh (any case), or empty when it is not a
    /// transform object.
    std::vector<std::string> stages_of(std::string_view mesh) const;

private:
    std::unordered_map<std::string, TransformObject> objects_;
};

}  // namespace skynet::formats
