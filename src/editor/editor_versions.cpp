#include "editor/editor_versions.h"

#include <string>

#include "retroeng/core/log_header.h"

namespace skynet::editor {
std::string EditorVersions::editor() {
#ifdef SKYNET_VERSION
    return std::string(SKYNET_VERSION);
#else
    return std::string("?");
#endif
}

std::string EditorVersions::build_date() { return SKYNET_BUILD_DATE; }

std::string EditorVersions::engine() {
    return std::string(retroeng::LogHeader::engine_version());
}

const std::string& EditorVersions::line() {
    static const std::string line = "SkyNetEdit " + editor() + " (" +
                                    build_date() + ") · RetroEng " + engine();
    return line;
}

}  // namespace skynet::editor
