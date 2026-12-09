#pragma once

// Port of SkyNet.Android/ModSync.cs: the player's mods folder (picked, or the
// picked SkyNET folder's mods/) mirrored into the game's mods folder, by the
// engine's run_mirror. A manifest beside the mods folder lists the top-level
// mods synced before: each is a scope the mirror owns (a file gone from the
// picked folder goes here too), nothing else in the mods folder is touched.
//
//   picked mods/  a/x.png, b.zip           manifest  a, b.zip, c
//   game   mods/  a/x.png, a/old.png, c/   ─► a/old.png and c/ go
//                 mine/ (made on the phone)    stays

#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "retroeng/platform/picked_tree.h"

namespace skynet::app {

/// How a mods sync ended.
enum class SyncOutcome {
    Done,
    /// The picked folder can no longer be read (permission revoked, gone).
    NoAccess,
    Failed,
};

struct SyncResult {
    SyncOutcome outcome = SyncOutcome::Done;
    /// Failed: why.
    std::string problem;
};

class ModSync {
public:
    /// A file copied: its path, done of total.
    using Progress = std::function<void(const std::string&, int, int)>;

    /// run_mirror's progress as one `progress` call per file change.
    static std::function<void(const retroeng::platform::MirrorProgress&)>
    per_file(Progress progress);

    /// The folder in `source` holding the mods: "" (the tree itself is the
    /// mods folder) or its top folder named `name` in any case ("Mods");
    /// nothing when it has none or cannot be read.
    static std::optional<std::string> folder(retroeng::platform::PickedTree& source,
                                             std::string_view name);

    /// Mirrors `folder` of `source` into `mods_dir`; blocks.
    static SyncResult run(retroeng::platform::PickedTree& source,
                          const std::string& folder, const std::string& mods_dir,
                          const Progress& progress);
};

}  // namespace skynet::app
