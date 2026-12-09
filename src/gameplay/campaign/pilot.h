#pragma once

// Port of SkyNet.Game/Campaign/Pilot.cs: the player's name and call sign
// (SKYNET.EXE v1.01): two 20-byte buffers, the name and the call sign after it.
// The edit takes up to 17 letters A-Z (no digits, spaces or punctuation) shown
// upper case, and an empty field takes the STRINGS.PRS default (DefaultName
// "noname", DefaultSign "ice"). Every copy is capitalised: the first letter
// upper case, the rest lower ("Noname"). DOS's save keeps both, and the
// multiplayer name is the same buffer.

#include <string>
#include <string_view>

namespace skynet::formats {
class PrsFile;
}

namespace skynet::campaign {

struct Pilot {
    /// The edit's maximum length for either field.
    static constexpr int name_length = 17;
    static constexpr int call_sign_length = 17;
    /// The DOS buffers' size: the longest a field can be.
    static constexpr int max_length = 20;
    /// STRINGS.PRS DefaultName / DefaultSign when the data has none.
    static constexpr const char* default_name = "noname";
    static constexpr const char* default_sign = "ice";

    std::string name;
    std::string call_sign;

    bool operator==(const Pilot& other) const {
        return name == other.name && call_sign == other.call_sign;
    }

    /// No name given (a session started without the dialog).
    static Pilot none() { return Pilot{}; }

    /// DOS's start-up pair, capitalised: "Noname", "Ice".
    static Pilot defaults();

    /// The pair an empty field falls back to: STRINGS.PRS DefaultName /
    /// DefaultSign (null: the code's defaults).
    static Pilot defaults(const formats::PrsFile* strings);

    /// Does the edit take `c` (letters only)? Non-ASCII bytes are refused.
    static bool allowed(char c);

    /// A field's text as the dialog shows it: upper case, letters only, at most
    /// `length` long.
    static std::string clean(std::string_view text, int length);

    /// The first letter upper case, the rest lower.
    static std::string capitalise(std::string_view text);

    /// What the dialog stores for its two fields: each capitalised, an empty
    /// one the default's.
    static Pilot from_fields(std::string_view name,
                             std::string_view call_sign,
                             const Pilot& defaults);

    /// FUN_0012daa8's codes: the letter after '#' is upper-cased, then #N is
    /// the name, #C the call sign, #P the subject player's name and #K the
    /// killer's; any other '#' stays as it is.
    std::string expand(std::string_view text, std::string_view player = {},
                       std::string_view killer = {}) const;
};

}  // namespace skynet::campaign
