#pragma once

// Port of SkyNet.Game/Storage/TreePaths.cs. Android: the file path of a folder
// picked with the system's folder picker (a tree URI's authority and document
// id), for the game to use it in place with All files access.
//
//   externalstorage  primary:SkyNET     ─► /storage/emulated/0/SkyNET
//                    home:SkyNET        ─► /storage/emulated/0/Documents/SkyNET
//                    1234-ABCD:SkyNET   ─► /storage/1234-ABCD/SkyNET (SD card)
//   downloads        raw:/storage/...   ─► /storage/...
//   anything else (cloud, msf:42)       ─► nothing

#include <optional>
#include <string>
#include <string_view>

namespace skynet::storage {

/// A tree URI's parts, decoded: content://<authority>/tree/<document>.
struct TreeUri {
    std::string authority;
    std::string document;
};

class TreePaths {
public:
    static constexpr const char* external_storage =
        "com.android.externalstorage.documents";
    static constexpr const char* downloads =
        "com.android.providers.downloads.documents";

    /// The picked folder's path; nothing when it has none (a cloud, a
    /// Downloads list entry).
    static std::optional<std::string> resolve(std::string_view authority,
                                              std::string_view document,
                                              std::string_view primary_root);

    /// The primary storage's root, from the app's external files folder;
    /// nothing when that is not on it.
    static std::optional<std::string> primary_root(std::string_view app_files);

    /// A tree URI's authority and document id (percent-decoded), e.g.
    /// "content://com.android.externalstorage.documents/tree/primary%3ASkyNET"
    /// ─► {externalstorage, "primary:SkyNET"}; nothing for any other text.
    static std::optional<TreeUri> parse(std::string_view uri);
};

}  // namespace skynet::storage
