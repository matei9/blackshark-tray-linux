#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
build=${BUILD_DIR:-"$root/build"}
tool=${APPIMAGETOOL:-appimagetool}
arch=$(uname -m)
appdir="$build/BlackSharkTray.AppDir"
output="$root/dist/BlackShark-Tray-$arch.AppImage"

cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build" --parallel
ctest --test-dir "$build" --output-on-failure
mkdir -p -- "$root/dist" "$appdir/usr/bin" "$appdir/usr/share/doc/blackshark-tray"
plugindir="$appdir/usr/lib/lv2/blackshark-mic.lv2"
install -d "$plugindir"
install -m755 "$build/lv2/blackshark-mic.lv2/blackshark-mic.so" "$plugindir/"
install -m644 "$build/lv2/blackshark-mic.lv2/"{manifest.ttl,mic.ttl} "$plugindir/"
strip --strip-unneeded "$plugindir/blackshark-mic.so"
install -m755 "$build/blackshark-tray" "$appdir/usr/bin/blackshark-tray"
strip "$appdir/usr/bin/blackshark-tray"
install -m755 "$root/packaging/AppRun" "$appdir/AppRun"
install -m644 "$root/packaging/blackshark-tray.desktop" "$appdir/blackshark-tray.desktop"
install -m644 "$root/packaging/blackshark-tray.svg" "$appdir/blackshark-tray.svg"
ln -sfn blackshark-tray.svg "$appdir/.DirIcon"
install -m644 "$root/README.md" "$appdir/usr/share/doc/blackshark-tray/README.md"
install -m644 "$root/packaging/71-blackshark-tray.rules" "$root/dist/71-blackshark-tray.rules"
# Build at a separate path so replacing the image works while the old version is running.
stage=$(mktemp -d "$root/dist/.package.XXXXXX")
staged="$stage/${output##*/}"
trap 'rm -f -- "$staged"; rmdir -- "$stage"' EXIT
ARCH="$arch" APPIMAGE_EXTRACT_AND_RUN=1 "$tool" --no-appstream "$appdir" "$staged"
chmod +x "$staged"
mv -fT -- "$staged" "$output"
