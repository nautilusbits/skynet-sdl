#!/bin/sh
# build.sh [dist-host|dev|release|test|dist|dist-linux|dist-android|android|clean] [cmake -D arguments]
# Fetches the pinned CMake (cmake/tools.lock) and hands over to
# cmake/build.cmake. Needs git, curl, tar and the internet: docs/building.md.
set -eu
root=$(cd "$(dirname "$0")" && pwd)

case "$(uname -s)-$(uname -m)" in
    Linux-x86_64) host=linux-x86_64; bin=bin ;;
    Darwin-*) host=macos-universal; bin=CMake.app/Contents/bin ;;
    *) echo "ERROR: no pinned tools for $(uname -s) $(uname -m)" >&2; exit 1 ;;
esac

SKYNET_TOOLS_DIR=${SKYNET_TOOLS_DIR:-$root/out/tools}
export SKYNET_TOOLS_DIR
pin=$(grep "^cmake $host " "$root/cmake/tools.lock")
version=$(echo "$pin" | cut -d' ' -f3)
sha256=$(echo "$pin" | cut -d' ' -f4)
url=$(echo "$pin" | cut -d' ' -f5)
dir=$SKYNET_TOOLS_DIR/cmake-$version-$host

sha256_of() {
    if command -v sha256sum >/dev/null; then
        sha256sum "$1"
    else
        shasum -a 256 "$1"
    fi | cut -d' ' -f1
}

# Hashed before it is unpacked, into a folder of its own, then renamed: a broken
# download never looks like a finished one.
if [ ! -x "$dir/$bin/cmake" ]; then
    echo "Fetching CMake $version"
    mkdir -p "$SKYNET_TOOLS_DIR"
    part=$(mktemp -d "$dir.part-XXXXXX")
    trap 'rm -rf "$part" "$part.tar"' EXIT
    curl -fL --retry 3 --silent --show-error -o "$part.tar" "$url"
    if [ "$(sha256_of "$part.tar")" != "$sha256" ]; then
        echo "ERROR: wrong SHA-256 of $url" >&2
        exit 1
    fi
    tar -xf "$part.tar" -C "$part" --strip-components=1
    chmod 755 "$part"
    mv "$part" "$dir"
    rm -f "$part.tar"
    trap - EXIT
fi

# Lower priority (inherited by Ninja and the compilers) keeps the desktop usable.
exec nice -n 10 "$dir/$bin/cmake" -DHOST=$host -P "$root/cmake/build.cmake" -- "$@"
