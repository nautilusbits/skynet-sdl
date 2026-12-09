# Android packaging

The game (`src/app/main.cpp`) is built as `libmain.so` and loaded by SDL's Java
activity. The engine is the checkout in `external/retroeng`; SDL3
and Dear ImGui come from the same top-level CMake project
(`../CMakeLists.txt`), which Gradle calls through `externalNativeBuild`. The
editor is not part of the APK.

## Requirements

- Android SDK with platform 37.2 (compileSdk; targetSdk is 36) and build-tools
  36.
- NDK `30.0.16248370` (r30); `minSdk` is 26 (the C# Android app's minimum).
- CMake `4.1.2` from the SDK (`sdk/cmake/4.1.2`).
- JDK 21 for Gradle (AGP 8.13.2, Gradle 8.13). Android Studio's bundled JBR may
  be newer; point `JAVA_HOME` at a 21 JDK.
- No shader compiler: the engine embeds its compiled shaders
  (`external/retroeng/README.md`, Shaders).

## Build

```sh
# With JAVA_HOME set to a JDK 21 and ANDROID_HOME to the SDK:
build android                  # out/android/app/outputs/apk/debug/app-debug.apk
android/gradlew -p android installDebug    # and install on the connected device
```

The default ABI is `arm64-v8a`; pass `-PSKYNET_ABI=x86_64` (or `armeabi-v7a`)
for another target. Gradle's externalNativeBuild builds the engine's patched SDL3 and the
engine (static libraries, all inside `libmain.so`) in one CMake tree under
`out/android/cxx/`.

## Data

The APK carries no game data. At a start without data the game asks for it
(`src/app/data_setup.cpp`, dialogs in `SetupUi.java`): either

- **in place**: with All files access the player picks the SkyNET folder
  copied to the phone (`gamedata/`, `shock/GAMEDATA`, `mods/`) and the game
  reads and writes it there (settings, saves, mods, logs); or
- **copy**: the picked folder is copied into the app's external files folder
  and its `mods/` (or a mods folder picked in Setup) is synced at every start.

A store build (`build android -DSKYNET_STORE_BUILD=true`) leaves All files
access out of the manifest (`app/src/store`) and always copies. Long-press
the launcher icon for **Setup**: change the folder, switch in place / copy,
pick or sync the mods. The game's log also goes to logcat (tag `SkyNET`).

The copy's layout:

```
Android/data/net.skynetport.skynet/files/
  gamedata/     the copied SkyNET folder (its data at any depth)
  mods/         mods, synced or made by the game
  saves/        saves and the settings file
  logs/         the game's log
```

For development, data pushed there is found without a dialog:

```sh
adb push gamedata/. /sdcard/Android/data/net.skynetport.skynet/files/gamedata
```

## Layout

- `app/src/main/java/org/libsdl/app/` — SDL's Java shim, copied from the pinned
  SDL commit in `external/retroeng/CMakeLists.txt`
  (`android-project/app/src/main/java`). Refresh these files when the SDL pin
  moves. They are Zlib licensed.
- `app/src/main/java/org/skynet/app/SkyNetActivity.java` — the activity;
  SDLActivity does the loading and calls `SDL_main`. `SetupUi.java` and
  `Backdrop.java` — the start-up setup's dialogs and All files access. The
  engine's SAF Java (`SafFiles`, `FolderPicker`) is copied from the checkout
  at build time (an SDK has it in its jar).
- `app/src/main/assets/` — files packaged with the app (none: the data lives in
  the external files folder).
- `app/src/main/res/` — label, theme, launcher icons (the C# Android app's).

## Release signing

`assembleRelease` (and `build dist`) signs the release APK with the keystore
`SKYNET_KEYSTORE` names (`SKYNET_KEYSTORE_PASSWORD`, `SKYNET_KEY_ALIAS`,
`SKYNET_KEY_PASSWORD`); without it the APK is unsigned. No keystore is kept in
the repository.
