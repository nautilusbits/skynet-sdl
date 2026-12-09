#pragma once

// Desktop: the folder the game's data comes from, as on Android the player
// picks the SkyNET folder (gamedata/ with MDMDMAP2.BSA, Future Shock in
// shock/ optional) and the game remembers that root.
//
//   --data ─► SKYNET_DATA ─► beside the program ─► remembered root ─► ask
//     │ none in it: fail   │ none in it: fail                         │
//                                       explain ─OK─► picker ─► data? ─yes─► Picked
//                                          │Cancel      ▲ Cancel    │no
//                                      Cancelled        └──OK── "pick again?" ─Cancel─► Cancelled
//
// A run nobody can answer (offscreen, scripted, a tool) never asks: Missing.
// --pick-data (DataAsk::Always) skips the program's folder and the
// remembered root; the picker opens at the remembered root.

#include <optional>
#include <string>
#include <vector>

namespace skynet::storage {

/// A box's answer.
enum class DataReply { Ok, Cancel };

/// The questions the lookup may ask; each call waits for the player.
class DataDialogs {
public:
    virtual ~DataDialogs() = default;

    /// A box with OK and Cancel.
    virtual DataReply ask(const std::string& text) = 0;

    /// The folder picker, opened at `start`; nothing when cancelled.
    virtual std::optional<std::string> pick(
        const std::optional<std::string>& start) = 0;
};

/// When the lookup may ask the player.
enum class DataAsk {
    /// Nobody can answer: fail instead.
    Never,
    /// When nothing else holds data.
    IfMissing,
    /// --pick-data: always, the program's folder and the remembered root
    /// skipped.
    Always,
};

/// Where the data came from; Missing and Cancelled found none.
enum class DataSource {
    Command,
    Environment,
    BesideProgram,
    Remembered,
    Picked,
    Missing,
    Cancelled,
};

/// What the lookup has to go on.
struct DataLookup {
    /// --data (the editor: else its Data folder preference).
    std::optional<std::string> command;
    /// SKYNET_DATA.
    std::optional<std::string> environment;
    /// The program's folder and the current one (GameDataLocator::locate).
    std::vector<std::string> base_dirs;
    /// The root picked before (the settings' dataRoot).
    std::optional<std::string> remembered;
    DataAsk ask = DataAsk::Never;
};

/// The lookup's answer.
struct DataFound {
    DataSource source = DataSource::Missing;
    /// The folder holding the data (GameData::open's).
    std::string data_dir;
    /// Picked and Remembered: the root to remember.
    std::string root;
    /// Missing: why, for the log and the error box.
    std::string problem;
};

class DataRoot {
public:
    /// The SkyNET root a picked folder stands for: itself when its gamedata/
    /// (any case) holds MDMDMAP2.BSA; its parent when it is that gamedata
    /// folder; itself when it holds the archive under another name. Nothing
    /// otherwise (Future Shock alone included).
    static std::optional<std::string> root_of(const std::string& picked);

    /// The data folder, by the order above.
    static DataFound find(const DataLookup& lookup, DataDialogs& dialogs);
};

}  // namespace skynet::storage
