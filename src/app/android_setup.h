#pragma once

// Android: the game's files at start, through DataSetup with the system's
// dialogs (android/.../SetupUi.java over JNI) and the engine's SAF picker.
//
//   main ─► android_files ─► DataSetup ─► SetupUi.java (dialogs, access)
//                                     └─► PickedTree (picker, copies)

#if defined(__ANDROID__)

#include <optional>

#include "app/data_setup.h"

namespace skynet::app {

/// The data and user folders; nothing when the user quits the setup.
std::optional<GameFiles> android_files();

}  // namespace skynet::app

#endif
