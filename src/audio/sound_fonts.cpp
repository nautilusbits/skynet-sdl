// Port of SkyNet.Game/Audio/SoundFonts.cs.

#include "audio/sound_fonts.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "retroeng/core/log.h"

namespace skynet::audio {

namespace fs = std::filesystem;

namespace {

constexpr char old_separator = '/';
constexpr std::int64_t mega_byte = 1 << 20;
#if defined(__ANDROID__)
constexpr std::int64_t max_megabytes = 128;
#else
constexpr std::int64_t max_megabytes = 256;
#endif
/// The read buffer: C#'s Stream.CopyTo size.
constexpr std::size_t buffer_bytes = 81920;

std::string upper(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

bool ends_with_ignore_case(std::string_view text, std::string_view tail) {
    return text.size() >= tail.size() &&
           upper(text.substr(text.size() - tail.size())) == upper(tail);
}

bool has_control(std::string_view text) {
    return std::any_of(text.begin(), text.end(), [](char c) {
        const auto u = static_cast<unsigned char>(c);
        return u < 0x20 || u == 0x7F;
    });
}

void too_large(std::string_view id, std::int64_t cap) {
    retroeng::Log::warn("Music", "SoundFont " + std::string(id) +
                                     " is larger than " +
                                     std::to_string(cap / mega_byte) +
                                     " MB; music plays the port's synth");
}

}  // namespace

std::int64_t SoundFonts::max_bytes() { return max_megabytes * mega_byte; }

bool SoundFonts::is_id(std::string_view id) {
    return id.size() > extension.size() && ends_with_ignore_case(id, extension) &&
           id.find("..") == std::string_view::npos &&
           id.find_first_of("/\\:") == std::string_view::npos &&
           !has_control(id);
}

std::string SoundFonts::from_setting(std::string_view stored) {
    if (is_id(stored)) {
        return std::string(stored);
    }

    // The old form: one slash after a non-empty mod name.
    const std::size_t slash = stored.find(old_separator);
    if (slash == std::string_view::npos || slash == 0 ||
        slash != stored.rfind(old_separator)) {
        return {};
    }

    const std::string_view file = stored.substr(slash + 1);
    const bool mod_ok =
        stored.substr(0, slash).find("..") == std::string_view::npos;
    return is_id(file) && mod_ok ? std::string(file) : std::string();
}

std::vector<std::string> SoundFonts::scan(const std::string& dir) {
    std::vector<std::string> found;
    std::error_code error;
    fs::directory_iterator it(fs::u8path(dir), error);
    for (; !error && it != fs::directory_iterator(); it.increment(error)) {
        std::error_code kind;
        if (!it->is_regular_file(kind)) {
            continue;
        }
        const std::string name = it->path().filename().u8string();
        if (is_id(name)) {
            found.push_back(name);
        }
    }

    std::sort(found.begin(), found.end(),
              [](const std::string& a, const std::string& b) {
                  return upper(a) < upper(b);
              });
    return found;
}

FontStamp SoundFonts::stamp(const std::string& dir, std::string_view id) {
    if (!is_id(id)) {
        return {};
    }

    const fs::path path = fs::u8path(dir) / fs::u8path(std::string(id));
    std::error_code error;
    const std::uintmax_t size = fs::file_size(path, error);
    if (error) {
        return {};
    }
    const fs::file_time_type time = fs::last_write_time(path, error);
    if (error) {
        return {};
    }
    return FontStamp{static_cast<std::int64_t>(size),
                     static_cast<std::int64_t>(time.time_since_epoch().count())};
}

std::optional<std::vector<std::uint8_t>> SoundFonts::read(
    const std::string& dir, std::string_view id) {
    return read(dir, id, max_bytes());
}

std::optional<std::vector<std::uint8_t>> SoundFonts::read(
    const std::string& dir, std::string_view id, std::int64_t cap) {
    if (!is_id(id)) {
        return std::nullopt;
    }

    const fs::path path = fs::u8path(dir) / fs::u8path(std::string(id));
    std::error_code error;
    if (!fs::is_regular_file(path, error)) {
        return std::nullopt;
    }

    const std::uintmax_t size = fs::file_size(path, error);
    if (error) {
        retroeng::Log::warn("Music", "SoundFont " + std::string(id) +
                                         " does not read: " + error.message());
        return std::nullopt;
    }
    if (size > static_cast<std::uintmax_t>(cap)) {
        too_large(id, cap);
        return std::nullopt;
    }

    std::ifstream in(path, std::ios::binary);
    if (!in) {
        retroeng::Log::warn("Music",
                            "SoundFont " + std::string(id) + " does not read");
        return std::nullopt;
    }

    // At most one byte over the cap is read (a file that grew meanwhile).
    std::vector<std::uint8_t> bytes;
    bytes.reserve(static_cast<std::size_t>(size));
    std::vector<char> buffer(buffer_bytes);
    while (in) {
        const std::int64_t room =
            cap + 1 - static_cast<std::int64_t>(bytes.size());
        in.read(buffer.data(),
                static_cast<std::streamsize>(
                    std::min<std::int64_t>(room, buffer_bytes)));
        const std::streamsize n = in.gcount();
        if (n <= 0) {
            break;
        }
        bytes.insert(bytes.end(), buffer.data(), buffer.data() + n);
        if (static_cast<std::int64_t>(bytes.size()) > cap) {
            too_large(id, cap);
            return std::nullopt;
        }
    }
    return bytes;
}

std::string SoundFonts::label(std::string_view id) {
    const std::string name = fs::u8path(std::string(id)).stem().u8string();
    return upper(name);
}

}  // namespace skynet::audio
