#pragma once

// Port of SkyNet.Game/Audio/SoundFonts.cs: the .sf2 files MUSIC = SOUNDFONT
// can play (issue #70), those right in the soundfonts/ folder beside the game
// (next to mods/). Not a mod: a bank changes no game data. An id is the file's
// name: Roland.SC-55.sf2.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace skynet::audio {

/// A .sf2 file's size and modification time: whether it changed.
struct FontStamp {
    std::int64_t size = -1;
    std::int64_t mtime = 0;

    bool operator==(const FontStamp& o) const {
        return size == o.size && mtime == o.mtime;
    }
};

class SoundFonts {
public:
    static constexpr std::string_view folder = "soundfonts";
    static constexpr std::string_view extension = ".sf2";

    /// The largest .sf2 read (a 2 GB bank would run the music thread out of
    /// memory): 256 MB, 128 MB on Android. GeneralUser GS is 31 MB.
    static std::int64_t max_bytes();

    /// Whether `id` is one this class makes: a file name ending .sf2, no
    /// folder, no "..", no slash, colon or control character (a hand-edited
    /// setting may hold anything).
    static bool is_id(std::string_view id);

    /// A saved setting as an id; builds that read the .sf2 from mods saved
    /// mod/file.sf2, which becomes file.sf2. "" when it is neither.
    static std::string from_setting(std::string_view stored);

    /// Every .sf2 right in `dir` (subfolders are not read; any case), by file
    /// name ignoring case; empty when there is none or the folder does not
    /// read.
    static std::vector<std::string> scan(const std::string& dir);

    /// The bytes of the .sf2 `id` in `dir`; nullopt when the id is not one,
    /// the file is gone, does not read or is larger than max_bytes().
    static std::optional<std::vector<std::uint8_t>> read(const std::string& dir,
                                                         std::string_view id);
    /// read with its own cap (tests).
    static std::optional<std::vector<std::uint8_t>> read(
        const std::string& dir, std::string_view id, std::int64_t cap);

    /// The stamp of the .sf2 `id` in `dir`; the default one when the id is
    /// not one or the file does not stat.
    static FontStamp stamp(const std::string& dir, std::string_view id);

    /// The name GAMEPLAY shows: the file's, without extension, upper case
    /// (GeneralUser-GS.sf2 -> GENERALUSER-GS).
    static std::string label(std::string_view id);
};

}  // namespace skynet::audio
