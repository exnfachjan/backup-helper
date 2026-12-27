#!/usr/bin/env bash
# Laedt die Abhaengigkeiten fuer Linux/macOS nach .deps und prueft ihre Pruefsummen.
# Linux braucht zusaetzlich die Pakete: build-essential cmake qt6-base-dev libsimde-dev unzip curl
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p .deps && cd .deps

fetch() { # ordner prueffile url sha256 [nur diese Pfade...]
  local dir=$1 test=$2 url=$3 sha=$4; shift 4
  if [ -e "$dir/$test" ]; then echo "$dir: vorhanden"; return; fi
  echo "$dir: lade $url"
  curl -fsSL --retry 3 -o "$dir.download" "$url"
  if command -v sha256sum >/dev/null; then echo "$sha  $dir.download" | sha256sum -c -
  else echo "$sha  $dir.download" | shasum -a 256 -c -; fi
  mkdir -p "$dir"
  case $url in
    *.zip) unzip -q -o "$dir.download" "$@" -d "$dir" ;;
    *) tar -xf "$dir.download" -C "$dir" ;;
  esac
  rm "$dir.download"
}

D=https://github.com/obsproject/obs-deps/releases/download/2026-10-23
fetch miniz miniz.c https://github.com/richgel999/miniz/releases/download/3.1.2/miniz-3.1.2.zip \
  f0446d863f9c19926ad9483c523fdc42e42b8d4a6a431d27e09d49c79a140d9a
fetch obs obs-studio-33.0.3/libobs/obs-module.h https://github.com/obsproject/obs-studio/archive/refs/tags/33.0.3.zip \
  85a9d6d3dcdb6c972a445e8f0b3c03e1db9d914e9666c3a94bf0a15df4cadce7 \
  'obs-studio-33.0.3/libobs/*' 'obs-studio-33.0.3/frontend/api/*'
if [ "$(uname)" = Darwin ]; then
  fetch qt lib/cmake/Qt6/Qt6Config.cmake $D/macos-deps-qt6-2026-10-23-universal.tar.xz \
    b216560cea8497207f9fc350c713716fb84aec6b973bb0ff8ac6add7734abad5
  fetch obsdeps include/simde/x86/sse2.h $D/macos-deps-2026-10-23-universal.tar.xz \
    6ded92c5d97f1d1b5effa07be13cc9f539826aa9c65013a15872328e39acffbf
fi
