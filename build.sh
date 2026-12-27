#!/usr/bin/env bash
# Baut das Plugin unter Linux/macOS nach dist/ und fuehrt die Kerntests aus.
#   --package    erstellt zusaetzlich das Archiv fuer die Veroeffentlichung
#   --test-hook  Steuerung ueber Umgebungsvariablen (nur fuer Tests)
set -euo pipefail
cd "$(dirname "$0")"
hook=OFF package=
for a in "$@"; do
  case $a in
    --package) package=1 ;;
    --test-hook) hook=ON ;;
    *) echo "Unbekannte Option: $a" >&2; exit 2 ;;
  esac
done
if [ -n "$package" ] && [ $hook = ON ]; then echo "Test-Builds werden nicht verpackt." >&2; exit 2; fi

tools/get-deps.sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DENABLE_TEST_HOOK=$hook
cmake --build build --parallel
build/core-test

if [ -n "$package" ]; then
  version=$(sed -n 's/^project(.* VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
  stage=dist/stage; rm -rf $stage; mkdir -p $stage
  cp LICENSE THIRD-PARTY.txt tools/install.sh $stage/; chmod +x $stage/install.sh
  if [ "$(uname)" = Darwin ]; then
    ditto dist/obs-full-backup.plugin $stage/obs-full-backup.plugin
    out=dist/Backup-Helper-$version-macos-universal.zip; rm -f "$out"
    ditto -c -k $stage "$out"
  else
    cp -a dist/obs-full-backup $stage/
    out=dist/Backup-Helper-$version-linux-$(uname -m).tar.gz
    tar -czf "$out" -C $stage .
  fi
  rm -rf $stage
  echo "Paket: $out"
fi
