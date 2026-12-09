#include "editor/save_target.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>
#include <system_error>

#include "retroeng/core/mod_order.h"

namespace skynet::editor {
namespace {

namespace fs = std::filesystem;

std::string trim(std::string text) {
    auto space = [](unsigned char c) { return std::isspace(c) != 0; };
    while (!text.empty() && space(static_cast<unsigned char>(text.front()))) {
        text.erase(text.begin());
    }
    while (!text.empty() && space(static_cast<unsigned char>(text.back()))) {
        text.pop_back();
    }
    return text;
}

bool equals_ignore_case(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool is_system_mod(const std::vector<std::string>& system_mods,
                   const std::string& name) {
    return std::any_of(system_mods.begin(), system_mods.end(),
                       [&](const std::string& other) {
                           return equals_ignore_case(other, name);
                       });
}

}  // namespace

std::optional<std::string> SaveTarget::folder(
    const std::string& mods_dir, std::string name,
    const std::vector<std::string>& system_mods, std::string& error) {
    name = trim(std::move(name));
    error.clear();
    if (!retroeng::ModOrder::is_name(name)) {
        error = "\"" + name + "\" is not a mod name (one folder name, no path)";
        return std::nullopt;
    }

    std::error_code code;
    const fs::path zip = fs::path(mods_dir) / (name + ".zip");
    if (is_system_mod(system_mods, name) || fs::exists(zip, code)) {
        error = name + ": " + zip_read_only;
        return std::nullopt;
    }

    return (fs::path(mods_dir) / name).string();
}

std::optional<std::string> SaveTarget::browsed(
    const std::string& mods_dir, const std::string& picked,
    const std::string& current, const std::vector<std::string>& system_mods,
    std::string& error) {
    error.clear();
    std::error_code code;
    fs::path dir = fs::absolute(picked, code);
    if (code) {
        error = picked + ": " + code.message();
        return std::nullopt;
    }
    dir = dir.lexically_normal();
    if (!dir.has_filename() && dir.has_parent_path()) {
        dir = dir.parent_path();
    }
    fs::path mods = fs::absolute(mods_dir, code).lexically_normal();
    if (code) {
        error = mods_dir + ": " + code.message();
        return std::nullopt;
    }
    if (!mods.has_filename() && mods.has_parent_path()) {
        mods = mods.parent_path();
    }

    if (equals_ignore_case(dir.string(), mods.string())) {
        return current;
    }

    if (!dir.has_parent_path() ||
        !equals_ignore_case(dir.parent_path().string(), mods.string())) {
        error = picked + ": not a folder mod in " + mods_dir;
        return std::nullopt;
    }

    const std::string name = dir.filename().string();
    return folder(mods_dir, name, system_mods, error) ? std::optional<std::string>(name)
                                                      : std::nullopt;
}

std::optional<std::string> SaveTarget::default_mod(
    const std::string& mods_dir, const std::vector<std::string>& enabled,
    const std::vector<std::string>& system_mods) {
    if (enabled.empty()) {
        return std::nullopt;
    }
    const std::string& name = enabled.back();
    std::string error;
    return folder(mods_dir, name, system_mods, error)
               ? std::optional<std::string>(name)
               : std::nullopt;
}

}  // namespace skynet::editor
