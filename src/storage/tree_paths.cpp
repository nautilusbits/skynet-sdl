#include "storage/tree_paths.h"

#include <cstddef>

namespace skynet::storage {

namespace {

constexpr std::string_view primary_volume = "primary";
constexpr std::string_view home_volume = "home";
constexpr std::string_view home_folder = "/Documents";
constexpr std::string_view raw_prefix = "raw:";
constexpr std::string_view volumes = "/storage/";
/// The app's external files folder: primary storage/Android/data/package/files.
constexpr std::string_view app_data = "/Android/data/";
constexpr std::string_view content_scheme = "content://";
constexpr std::string_view tree_part = "/tree/";
constexpr int hex_base = 16;
constexpr int not_hex = -1;

int hex(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return not_hex;
}

// "primary%3AA" ─► "primary:A"; nothing for a broken escape.
std::optional<std::string> decoded(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') {
            out += text[i];
            continue;
        }
        if (i + 2 >= text.size()) {
            return std::nullopt;
        }
        const int high = hex(text[i + 1]);
        const int low = hex(text[i + 2]);
        if (high == not_hex || low == not_hex) {
            return std::nullopt;
        }
        out += static_cast<char>(high * hex_base + low);
        i += 2;
    }
    return out;
}

// A path on the storage volumes only, with no .. or . part to climb out.
std::optional<std::string> contained(std::optional<std::string> path) {
    if (!path || path->compare(0, volumes.size(), volumes) != 0) {
        return std::nullopt;
    }

    std::size_t start = 0;
    for (;;) {
        const std::size_t slash = path->find('/', start);
        const std::string_view part =
            std::string_view(*path).substr(start, slash == std::string::npos
                                                      ? std::string::npos
                                                      : slash - start);
        if (part == "." || part == "..") {
            return std::nullopt;
        }
        if (slash == std::string::npos) {
            return path;
        }
        start = slash + 1;
    }
}

std::optional<std::string> path_of(std::string_view authority,
                                   std::string_view document,
                                   std::string_view primary_root) {
    if (authority == TreePaths::downloads &&
        document.compare(0, raw_prefix.size(), raw_prefix) == 0) {
        return std::string(document.substr(raw_prefix.size()));
    }

    const std::size_t colon = document.find(':');
    if (authority != TreePaths::external_storage ||
        colon == std::string_view::npos) {
        return std::nullopt;
    }

    const std::string_view volume = document.substr(0, colon);
    std::string root;
    if (volume == primary_volume) {
        root = std::string(primary_root);
    } else if (volume == home_volume) {
        root = std::string(primary_root) + std::string(home_folder);
    } else {
        root = std::string(volumes) + std::string(volume);
    }

    // The folder inside the volume, without slashes at its ends.
    std::string_view folder = document.substr(colon + 1);
    while (!folder.empty() && folder.front() == '/') {
        folder.remove_prefix(1);
    }
    while (!folder.empty() && folder.back() == '/') {
        folder.remove_suffix(1);
    }
    return folder.empty() ? root : root + "/" + std::string(folder);
}

}  // namespace

std::optional<std::string> TreePaths::resolve(std::string_view authority,
                                              std::string_view document,
                                              std::string_view primary_root) {
    return contained(path_of(authority, document, primary_root));
}

std::optional<std::string> TreePaths::primary_root(std::string_view app_files) {
    const std::size_t at = app_files.find(app_data);
    if (at == std::string_view::npos) {
        return std::nullopt;
    }
    return std::string(app_files.substr(0, at));
}

std::optional<TreeUri> TreePaths::parse(std::string_view uri) {
    if (uri.compare(0, content_scheme.size(), content_scheme) != 0) {
        return std::nullopt;
    }

    // content://<authority>/tree/<document>[/document/...]
    const std::string_view rest = uri.substr(content_scheme.size());
    const std::size_t tree = rest.find(tree_part);
    if (tree == std::string_view::npos || tree == 0) {
        return std::nullopt;
    }

    std::string_view document = rest.substr(tree + tree_part.size());
    document = document.substr(0, document.find('/'));
    const std::optional<std::string> id = decoded(document);
    if (!id || id->empty()) {
        return std::nullopt;
    }
    return TreeUri{std::string(rest.substr(0, tree)), *id};
}

}  // namespace skynet::storage
