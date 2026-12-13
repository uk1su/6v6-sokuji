#!/bin/bash
set -euo pipefail
MK_SOURCE_DIR="$(cd "$(dirname "$0")" && pwd)"
if [ "$(uname -s)" != Darwin ]; then echo 'macOS is required.' >&2; exit 1; fi
if pgrep -x OBS >/dev/null; then echo 'Close OBS completely before installing.' >&2; exit 1; fi
if [ -d "$MK_SOURCE_DIR/mk-rank-sender.plugin" ]; then
  MK_BUNDLE="$MK_SOURCE_DIR/mk-rank-sender.plugin"
else
  bash "$MK_SOURCE_DIR/build-macos.sh"
  MK_BUNDLE="$MK_SOURCE_DIR/build-macos/mk-rank-sender.plugin"
fi
MK_PARENT="$HOME/Library/Application Support/obs-studio/plugins"
mkdir -p "$MK_PARENT"
MK_STAGED="$MK_PARENT/.mk-rank-sender-staging-$$.plugin"
MK_TARGET="$MK_PARENT/mk-rank-sender.plugin"
MK_BACKUP="$MK_PARENT/mk-rank-sender.plugin.backup-$(date +%Y%m%d-%H%M%S)-$$"
if [ -e "$MK_STAGED" ]; then echo 'Staging path already exists.' >&2; exit 1; fi
cp -R "$MK_BUNDLE" "$MK_STAGED"
if [ -e "$MK_TARGET" ]; then mv "$MK_TARGET" "$MK_BACKUP"; echo "Previous plugin preserved: $MK_BACKUP"; fi
if ! mv "$MK_STAGED" "$MK_TARGET"; then
  if [ -e "$MK_BACKUP" ] && [ ! -e "$MK_TARGET" ]; then mv "$MK_BACKUP" "$MK_TARGET"; fi
  echo 'Installation failed; inspect the backup and staging paths.' >&2
  exit 1
fi
xattr -cr "$MK_TARGET" 2>/dev/null || true
codesign --force --deep --sign - "$MK_TARGET" 2>/dev/null || true
echo "Installed: $MK_TARGET"
echo 'Start OBS, open Docks > 即時集計 and check the current OBS log for loaded v1.3.1.'
