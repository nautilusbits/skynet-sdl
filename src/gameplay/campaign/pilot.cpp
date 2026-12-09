// Port of SkyNet.Game/Campaign/Pilot.cs.

#include "gameplay/campaign/pilot.h"

#include <cctype>
#include <cstddef>

#include "formats/prs_file.h"

namespace skynet::campaign {

namespace {

char upper(char c) {
    return static_cast<char>(
        std::toupper(static_cast<unsigned char>(c)));
}

char lower(char c) {
    return static_cast<char>(
        std::tolower(static_cast<unsigned char>(c)));
}

}  // namespace

Pilot Pilot::defaults() { return defaults(nullptr); }

Pilot Pilot::defaults(const formats::PrsFile* strings) {
    const std::string name =
        strings != nullptr ? strings->text("DefaultName", default_name)
                           : std::string(default_name);
    const std::string sign =
        strings != nullptr ? strings->text("DefaultSign", default_sign)
                           : std::string(default_sign);
    return Pilot{capitalise(name), capitalise(sign)};
}

bool Pilot::allowed(char c) {
    const char up = upper(c);
    return up >= 'A' && up <= 'Z';
}

std::string Pilot::clean(std::string_view text, int length) {
    std::string out;
    out.reserve(static_cast<std::size_t>(length));
    for (const char raw : text) {
        if (static_cast<int>(out.size()) < length && allowed(raw)) {
            out.push_back(upper(raw));
        }
    }
    return out;
}

std::string Pilot::capitalise(std::string_view text) {
    if (text.empty()) {
        return {};
    }

    std::string out;
    out.reserve(text.size());
    out.push_back(upper(text.front()));
    for (std::size_t i = 1; i < text.size(); ++i) {
        out.push_back(lower(text[i]));
    }
    return out;
}

Pilot Pilot::from_fields(std::string_view name, std::string_view call_sign,
                         const Pilot& defaults) {
    const std::string cleaned_name = clean(name, name_length);
    const std::string cleaned_sign = clean(call_sign, call_sign_length);
    return Pilot{
        !cleaned_name.empty() ? capitalise(cleaned_name) : defaults.name,
        !cleaned_sign.empty() ? capitalise(cleaned_sign) : defaults.call_sign};
}

std::string Pilot::expand(std::string_view text, std::string_view player,
                          std::string_view killer) const {
    if (text.find('#') == std::string_view::npos) {
        return std::string(text);
    }

    std::string out;
    out.reserve(text.size() + 16);
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '#' && i + 1 < text.size()) {
            std::string_view with;
            bool replaced = true;
            switch (upper(text[i + 1])) {
                case 'N':
                    with = name;
                    break;
                case 'C':
                    with = call_sign;
                    break;
                case 'P':
                    with = player;
                    break;
                case 'K':
                    with = killer;
                    break;
                default:
                    replaced = false;
                    break;
            }
            if (replaced) {
                out.append(with);
                ++i;
                continue;
            }
        }

        out.push_back(text[i]);
    }

    return out;
}

}  // namespace skynet::campaign
