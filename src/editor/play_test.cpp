#include "editor/play_test.h"

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <system_error>

#include "editor/edit_document.h"

namespace skynet::editor {

namespace {

// C#'s "0.##": at most two decimals, no trailing zeros and no bare dot.
std::string number(float value) {
    char text[32] = {};
    std::snprintf(text, sizeof(text), "%.2f", static_cast<double>(value));
    std::string out = text;
    if (out.find('.') != std::string::npos) {
        while (!out.empty() && out.back() == '0') {
            out.pop_back();
        }
        if (!out.empty() && out.back() == '.') {
            out.pop_back();
        }
    }
    if (out == "-0") {
        out = "0";
    }
    return out;
}

}  // namespace

const char* PlayTest::game_exe() {
    // The game beside the editor, named as the C# port's is: a SkyNET folder's
    // own SKYNET.EXE is the DOS game and stays untouched.
#ifdef _WIN32
    return "skynet-sdl.exe";
#else
    return "skynet-sdl";
#endif
}

std::string PlayTest::folder(const std::string& mods_dir) {
    return (std::filesystem::path(mods_dir) / mod_name).string();
}

std::vector<std::string> PlayTest::write(EditDocument& doc,
                                         const std::string& mods_dir) {
    return doc.write_copy(folder(mods_dir));
}

void PlayTest::remove(const std::string& mods_dir) {
    std::error_code error;
    const std::filesystem::path path = folder(mods_dir);
    if (std::filesystem::exists(path, error)) {
        std::filesystem::remove_all(path, error);
    }
}

std::vector<std::string> PlayTest::arguments(
    const std::optional<std::string>& data_dir, const std::string& mods_dir,
    const std::vector<std::string>& user_mods, int map, int link_port,
    const std::optional<retroeng::Vec3>& eye,
    const std::optional<float>& yaw_degrees) {
    std::vector<std::string> mods;
    for (const std::string& mod : user_mods) {
        // The scratch mod goes on top once, whatever the user's order held.
        bool same = mod.size() == std::char_traits<char>::length(mod_name);
        if (same) {
            for (std::size_t i = 0; i < mod.size(); ++i) {
                const char a = static_cast<char>(
                    std::tolower(static_cast<unsigned char>(mod[i])));
                const char b = static_cast<char>(
                    std::tolower(static_cast<unsigned char>(mod_name[i])));
                if (a != b) {
                    same = false;
                    break;
                }
            }
        }
        if (!same) {
            mods.push_back(mod);
        }
    }
    mods.emplace_back(mod_name);

    std::string mod_list;
    for (const std::string& mod : mods) {
        if (!mod_list.empty()) {
            mod_list += ',';
        }
        mod_list += mod;
    }

    std::vector<std::string> args;
    if (data_dir) {
        args.emplace_back("--data");
        args.push_back(*data_dir);
    }

    args.emplace_back("--mods-dir");
    args.push_back(mods_dir);
    args.emplace_back("--mod");
    args.push_back(mod_list);
    args.emplace_back("--map");
    args.push_back(std::to_string(map));
    args.emplace_back("--no-briefing");
    args.emplace_back("--editor-link");
    args.push_back(std::to_string(link_port));

    if (eye) {
        args.emplace_back("--pos");
        args.push_back(number(eye->x) + "," + number(eye->y) + "," +
                       number(eye->z));
    }

    if (yaw_degrees) {
        args.emplace_back("--yaw");
        args.push_back(number(*yaw_degrees));
    }

    return args;
}

}  // namespace skynet::editor
