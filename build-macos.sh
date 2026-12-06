#!/bin/bash
set -euo pipefail
MK_SOURCE_DIR="$(cd "$(dirname "$0")" && pwd)"
if [ "$(uname -s)" != Darwin ]; then
  echo 'This script requires macOS with Xcode command line tools.' >&2
  exit 1
fi
: "${OBS_SOURCE_DIR:?Set OBS_SOURCE_DIR to an OBS source checkout matching your installed OBS.}"
: "${QT_SDK:?Set QT_SDK to the matching Qt 6 development SDK prefix.}"
MK_OBS_APP="${OBS_INSTALL_DIR:-/Applications/OBS.app}"
MK_BUILD_DIR="$MK_SOURCE_DIR/build-macos"
MK_ARCH="${MK_TARGET_ARCH:-$(uname -m)}"
command -v cmake >/dev/null
xcrun --find clang++ >/dev/null
test -f "$OBS_SOURCE_DIR/libobs/obs.h"
test -d "$MK_OBS_APP/Contents/Frameworks"
cmake -S "$MK_SOURCE_DIR" -B "$MK_BUILD_DIR" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="$MK_ARCH" \
  -DOBS_SOURCE_DIR="$OBS_SOURCE_DIR" -DOBS_INSTALL_DIR="$MK_OBS_APP" -DQT_SDK="$QT_SDK"
cmake --build "$MK_BUILD_DIR" --config Release --parallel 2
ctest --test-dir "$MK_BUILD_DIR" -C Release --output-on-failure
MK_BUNDLE="$MK_BUILD_DIR/mk-rank-sender.plugin"
test -f "$MK_BUNDLE/Contents/MacOS/mk-rank-sender"
test -f "$MK_BUNDLE/Contents/Resources/templates.mkr"
test -f "$MK_BUNDLE/Contents/Info.plist"
/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$MK_BUNDLE/Contents/Info.plist"
file "$MK_BUNDLE/Contents/MacOS/mk-rank-sender"
otool -L "$MK_BUNDLE/Contents/MacOS/mk-rank-sender"
codesign --force --sign - "$MK_BUNDLE"
echo "Build and core tests finished: $MK_BUNDLE"
echo 'OBS loading, dock display and live capture must still be tested on this Mac.'
