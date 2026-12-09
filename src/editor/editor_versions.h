#pragma once

// Port of SkyNet.Edit/EditorVersions.cs: the editor's and the engine's versions
// and the build date, the status bar's corner, the splash and Help > About.
// C# reads them from the assemblies at run time (BuildInfo); the port takes the
// version from CMake (SKYNET_VERSION) and the build date from the compiler.

#include <string>

namespace skynet::editor {

class EditorVersions {
public:
    /// The editor's version, e.g. "0.37.0".
    static std::string editor();

    /// The editor's build date, e.g. "2026-10-19".
    static std::string build_date();

    /// The RetroEng engine's version the editor runs on, e.g. "0.28.0".
    static std::string engine();

    /// "SkyNetEdit 0.37.0 (2026-10-19) · RetroEng 0.28.0".
    static const std::string& line();
};

}  // namespace skynet::editor
