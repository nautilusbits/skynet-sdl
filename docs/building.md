# Building

Needs git and the internet. Compiler, CMake and Ninja are pinned
(`cmake/tools.lock`), downloaded, checked (SHA-256) and unpacked into
`out/tools` by the first build: Zig's clang on Windows and Linux (x64), Apple
clang (Xcode's command line tools) on macOS.

The engine, RetroEng, is not in this repository. It is public as a binary
SDK; its source is private.

## From the RetroEng SDK

1. Download the archive of the platform you build for from
   [RetroEng SDK 1.0.0](https://github.com/nautilusbits/retroeng-packages/releases/tag/sdk-1.0.0)
   (`retroeng-sdk-1.0.0-windows-x64.zip`, `-linux-x64.tar.gz`,
   `-android-arm64.tar.gz`) and check it against `SHA256SUMS`. The build does
   not fetch it.
2. Unpack it. The folder to pass is the one holding `lib/cmake/RetroEng`.
3. Pass it as `-DSKYNET_RETROENG_SDK=<folder>`:

Windows (cmd):

```
build.cmd -DSKYNET_RETROENG_SDK=C:/sdk/retroeng-sdk-1.0.0-windows-x64
```

Linux:

```sh
./build.sh -DSKYNET_RETROENG_SDK=$HOME/sdk/retroeng-sdk-1.0.0-linux-x64
```

Android (the arm64 SDK; Gradle gets it as `-P`):

```
build android -DSKYNET_RETROENG_SDK=<unpacked android-arm64 SDK>
```

The same argument works with `dev`, `release` and `test` (`test` then runs
the game's tests only: the SDK ships none of the engine's). Forward slashes
in the Windows path are safest. No engine build, no `out/deps`; SDL3 is
static inside the SDK, so no SDL3 library ships beside the exes, and
`licences/` gets the SDK's `LICENSE.txt` and `THIRD-PARTY-NOTICES.txt`.

An SDK serves one platform, so build one platform per call (`build` packs
this machine's). `build dist`, which packs every platform at once, checks the
engine checkout below and does not take an SDK.

## From an engine checkout

Put an engine checkout in `external/retroeng`, or pass
`-DRETROENG_DIR=<checkout>`. `cmake/retroeng.lock` names the engine commit this
commit of the game is tested with; another one builds with a warning, and
`build dist` refuses it.

## Commands

| Command (`./build.sh` on Linux and macOS) | Makes |
| --- | --- |
| `build` or `build dist-host` | this machine's package only, in `dist/` (below) |
| `build dev` | `out/dev`: quick to compile, symbols, asserts |
| `build release` | `out/release`: -O3, symbols beside the exe |
| `build test` | the dev build's tests, run in `out/dev` |
| `build dist` | `dist/skynet-sdl-<version>-<platform>/` and its archive, for every platform this machine builds (below) |
| `build android` | `out/android/app/outputs/apk/debug/app-debug.apk` ([android/README.md](../android/README.md)) |
| `build clean` | removes `out` but the tools and Zig's cache |

Further `-D` arguments go to CMake (to Gradle for `android`). Builds write only
to `out/` and `dist/`.

- Tests read the game's data from `SKYNET_DATA` and `SKYNET_TEST_DATA` (set
  both to a `gamedata` folder); without them those tests are skipped.
- Tests are doctest's (the engine's `doctest::doctest`; an SDK ships none, so
  `tests/CMakeLists.txt` fetches the same pinned commit). Each
  `tests/<area>/<name>_tests.cpp` holds `TEST_SUITE("<name>")`; CTest runs it
  as `skynet_tests.<name>`. `skynet_tests` alone runs all and ends with
  `all skynet tests passed`; it takes doctest's options, e.g.
  `--test-suite=palette`, `--test-case="robot_ai*"`, `--list-test-cases`.
- `SKYNET_TOOLS_DIR` names another folder for the tools, to share them between
  checkouts.
- IDEs: `CMakePresets.json` has the same `dev` and `release` folders. Run
  `build` once first: it fetches the tools.
- SDL3 is the engine's (`RETROENG_SDL3=fetch`): the pinned commit with the
  engine's patches (`external/retroeng/cmake/sdl3`), static inside the exes,
  so no SDL3 library ships beside them. Its sources are fetched once, in
  `out/deps`. The log's first lines name it: `SDL 3.5.0 (RetroEng fixes 1)`.
- A game built against a public, stock SDL3 (`RETROENG_SDL3=package`, a
  stock `SDL3.dll`) builds and runs but can show the Direct3D 12 fault the
  patches fix: a frame binding more than 2 048 samplers draws wrong or black
  textures and can lose the device (error 554, removed device). The
  supported path is the engine's SDL3.
- Linux programs run on glibc 2.28 (Debian 10, RHEL 8) or newer.
- Linux needs no -dev packages: SDL3's headers (X11, Wayland, ALSA, PulseAudio,
  DBus, udev) are pinned Debian packages (`cmake/linux-sysroot.lock`).
- `dist` packs the host (`windows-x64` .zip, `linux-x64` or `macos-<arch>`
  .tar.gz), on Windows also `linux-x64`, cross-compiled by Zig in
  `out/release-linux`, and with `ANDROID_HOME` set
  `skynet-sdl-<version>-android.apk`, Gradle's release APK signed by the
  keystore `SKYNET_KEYSTORE` names (with `SKYNET_KEYSTORE_PASSWORD`,
  `SKYNET_KEY_ALIAS`, `SKYNET_KEY_PASSWORD`). macOS is built by GitHub
  Actions. A failing optional platform is reported at the end; only the
  host's fails the build. `dist-host`, `dist-linux`, `dist-android` pack one.
- Game packages carry no debug info (it holds the build machine's paths).
  Windows PDBs go to `skynet-sdl-<version>-symbols-windows-x64.zip`: keep it
  per release; a crash report without them lists `module+0xOFFSET`, resolved
  against it. Linux release exes carry no symbols: Zig 0.17.1's `objcopy`
  cannot split ELF debug info off yet.
- On Windows the Linux build compiles the sysroot's `pkgconf` and
  `wayland-scanner` from pinned sources (`cmake/linux-sysroot.lock`).
- The build date a program shows is its commit's; `SOURCE_DATE_EPOCH` sets
  another.

Layout: `build.cmd`/`build.sh` fetch CMake and start `cmake/build.cmake`, the
driver; `cmake/toolchains/zig.cmake` is the compiler, `cmake/engine.cmake` the
engine and SDL3, `cmake/package.cmake` what `dist` holds.
