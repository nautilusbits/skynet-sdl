#include "ui/menu/detail_guess.h"

#include <regex>
#include <string>

#include "render/level.h"
#include "core/options.h"

namespace skynet::menu {
namespace {

struct Rule {
    const char* pattern;
    Detail detail;
};

/// DetailGuess.Rules, in order (case-insensitive, as the C# RegexOptions say).
constexpr Rule rules[] = {
    {"Adreno|Mali|PowerVR|Xclipse|Immortalis|Maleoon|llvmpipe|SwiftShader|Basic Render",
     Detail::Low},
    {"Intel.*\\bHD Graphics", Detail::Low},
    {"Intel.*\\bArc\\b.*\\b[AB]\\d{3}", Detail::High},
    {"Intel|Apple", Detail::Medium},
    {"Radeon(\\(TM\\))?\\s*(Graphics|Vega|\\d{3}M\\b)", Detail::Medium},
    {"\\bMX\\s?\\d{3}|GTX 1050|GTX 1650|GT 1030|\\bRX 5[56]0\\b|RX 6[45]00",
     Detail::Medium},
};

}  // namespace

Detail DetailGuess::pick(std::string_view gpu) {
    const std::string name(gpu);
    for (const Rule& rule : rules) {
        const std::regex pattern(rule.pattern,
                                 std::regex::ECMAScript |
                                     std::regex::icase);
        if (std::regex_search(name, pattern)) {
            return rule.detail;
        }
    }

    return Detail::High;
}

}  // namespace skynet::menu
