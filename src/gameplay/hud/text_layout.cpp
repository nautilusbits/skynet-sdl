#include "gameplay/hud/text_layout.h"

namespace skynet::hud {

std::string wrap(std::string_view text, const Advance& advance,
                 int width_px) {
    std::string src;
    src.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
            src.push_back(' ');
            ++i;
        } else if (text[i] == '\n' || text[i] == '\r') {
            src.push_back(' ');
        } else {
            src.push_back(text[i]);
        }
    }

    std::string output;
    output.reserve(src.size() + 16);
    std::string line;
    int x = 0;
    std::size_t i = 0;
    while (i < src.size()) {
        const char c = src[i];
        const int adv = advance(c);
        if (c != ' ' && x + adv >= width_px && !line.empty()) {
            const std::size_t cut = line.rfind(' ');
            if (cut != std::string::npos) {
                output.append(line, 0, cut + 1);
                output.append("\r\n");
                line.erase(0, cut + 1);
            } else {
                output.append(line);
                output.append("\r\n");
                line.clear();
            }

            x = 0;
            for (const char k : line) {
                x += advance(k);
            }

            continue;  // this character is measured again
        }

        line.push_back(c);
        x += adv;
        ++i;
    }

    output.append(line);
    return output;
}

std::vector<std::string> lines(std::string_view wrapped) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        const std::size_t at = wrapped.find("\r\n", start);
        if (at == std::string_view::npos) {
            out.emplace_back(wrapped.substr(start));
            break;
        }
        out.emplace_back(wrapped.substr(start, at - start));
        start = at + 2;
    }
    return out;
}

}  // namespace skynet::hud
