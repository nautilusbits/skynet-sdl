#pragma once

// The game's text tables (MDMDBRIF.BSA): STRINGS.PRS and VOICE.PRS.

#include <optional>
#include <string>
#include <string_view>

#include "formats/prs_file.h"

namespace skynet::formats {
class GameData;
}

namespace skynet::campaign {

class SessionTexts {
public:
    explicit SessionTexts(const formats::GameData& data);

    /// STRINGS.PRS's text for `key` (its first, [english], definition);
    /// `fallback` without the file or the key.
    std::string text(std::string_view key, std::string_view fallback) const;

    /// STRINGS.PRS (null: not in the data).
    const formats::PrsFile* strings() const noexcept {
        return strings_ ? &*strings_ : nullptr;
    }

    /// Voice `id`'s sound file, upper case (VOICE.PRS); empty: none.
    std::string voice_file(int id) const;

private:
    std::optional<formats::PrsFile> strings_;
    std::optional<formats::PrsFile> voices_;
};

}  // namespace skynet::campaign
