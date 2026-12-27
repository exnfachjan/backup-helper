#!/usr/bin/env bash
# Installs Backup Helper for the current user. Run: bash install.sh
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
if pgrep -x obs >/dev/null || pgrep -x OBS >/dev/null; then echo "Please close OBS first."; exit 1; fi

install_to() { # source target
  mkdir -p "$(dirname "$2")"
  rm -rf "$2"
  cp -R "$1" "$2"
  echo "Installed: $2"
}

if [ "$(uname)" = Darwin ]; then
  target="$HOME/Library/Application Support/obs-studio/plugins/obs-full-backup.plugin"
  install_to "$here/obs-full-backup.plugin" "$target"
  # The plugin has no paid Apple certificate, so macOS would block the download otherwise
  xattr -dr com.apple.quarantine "$target" 2>/dev/null || true
else
  flatpak="$HOME/.var/app/com.obsproject.Studio"
  if [ -d "$flatpak" ]; then install_to "$here/obs-full-backup" "$flatpak/data/obs-studio/plugins/obs-full-backup"; fi
  if [ ! -d "$flatpak" ] || command -v obs >/dev/null; then
    install_to "$here/obs-full-backup" "${XDG_DATA_HOME:-$HOME/.local/share}/obs-studio/plugins/obs-full-backup"
  fi
fi
echo "In OBS: Tools > Backup and Restore"
