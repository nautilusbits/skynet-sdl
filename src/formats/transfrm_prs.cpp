#include "formats/transfrm_prs.h"

#include <utility>

#include "formats/text_lines.h"

namespace skynet::formats {

TransfrmPrs TransfrmPrs::parse(ByteSpan bytes) {
    TransfrmPrs table;
    std::string name;
    std::string type;
    std::vector<std::string> frames;

    const auto flush = [&] {
        if (!name.empty() && frames.size() > 1) {
            table.objects_[name] = TransformObject{name, type, frames};
        }
        name.clear();
        type.clear();
        frames.clear();
    };

    for (const std::string& line : text_lines::split(bytes)) {
        if (line.empty() || line[0] == ';') {
            continue;
        }
        if (line[0] == '[') {
            flush();
            continue;
        }

        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) {
            continue;
        }

        const std::string key = text_lines::to_lower(
            text_lines::strip(std::string_view(line).substr(0, equals)));
        const std::string value =
            text_lines::strip(std::string_view(line).substr(equals + 1));
        if (key == "name") {
            name = text_lines::to_lower(value);
        } else if (key == "type") {
            type = value;
        } else if (key.rfind("frame", 0) == 0 && key != "frames") {
            frames.push_back(text_lines::to_lower(value));
        }
    }
    flush();
    return table;
}

std::vector<std::string> TransfrmPrs::stages_of(std::string_view mesh) const {
    const auto found = objects_.find(text_lines::to_lower(mesh));
    return found != objects_.end() ? found->second.frames
                                   : std::vector<std::string>{};
}

}  // namespace skynet::formats
