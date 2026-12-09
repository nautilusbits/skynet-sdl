#include "formats/prs_file.h"

#include "formats/text_lines.h"

namespace skynet::formats {

PrsFile PrsFile::parse(ByteSpan bytes) {
    PrsFile file;
    for (const std::string& line : text_lines::split(bytes)) {
        if (line.empty() || line[0] == ';' || line[0] == '[') {
            continue;
        }
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos || equals == 0) {
            continue;
        }

        const std::string key =
            text_lines::strip(std::string_view(line).substr(0, equals));
        if (file.values_.find(key) != file.values_.end()) {
            continue;
        }
        file.values_[key] =
            text_lines::strip(std::string_view(line).substr(equals + 1));
        file.keys_.push_back(key);
    }
    return file;
}

std::string PrsFile::text(std::string_view key,
                          std::string_view fallback) const {
    const auto found = values_.find(std::string(key));
    return found != values_.end() ? found->second : std::string(fallback);
}

}  // namespace skynet::formats
