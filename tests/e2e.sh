#!/usr/bin/env bash
# Startet ein echtes OBS, sichert es, loescht die Originale und stellt alles wieder her.
# NUR auf Wegwerf-Rechnern (CI) ausfuehren: ersetzt die OBS-Konfiguration des Benutzers.
# Aufruf: e2e.sh <gebautes Plugin (Test-Build)>
set -euo pipefail
[ "${CI:-}" = true ] || { echo "Nur in CI ausfuehren."; exit 2; }
plugin=$1
work=$(mktemp -d); work=$(cd "$work" && pwd -P)
if [ "$(uname)" = Darwin ]; then
  config="$HOME/Library/Application Support/obs-studio"
  plugins="$config/plugins"; obs=/Applications/OBS.app/Contents/MacOS/OBS; proc=OBS
  demo="$plugins/demo.plugin/Contents/Resources"
else
  config="$HOME/.config/obs-studio"
  plugins="$HOME/.local/share/obs-studio/plugins"; obs=$(command -v obs); proc=obs
  demo="$plugins/demo/data"
fi
restorelog="${TMPDIR:-/tmp}/obs-full-backup-restore.log"

dump() {
  echo "--- Ausgabe"; tail -40 "$work/out.txt" 2>/dev/null || true
  echo "--- OBS-Log"; tail -60 "$(ls -t "$config"/logs/*.txt 2>/dev/null | head -1)" 2>/dev/null || true
  echo "--- Hilfsprogramm"; cat "$restorelog" 2>/dev/null || true
  ls -la "$(dirname "$config")" | grep obs || true
  if [ "$(uname)" = Darwin ]; then screencapture -x screen.png 2>/dev/null || true; fi
}
fail() { echo "FEHLER: $1"; dump; exit 1; }
waitfor() { # sekunden beschreibung befehl...
  local n=$1 what=$2; shift 2
  for _ in $(seq "$n"); do if "$@" >/dev/null 2>&1; then return 0; fi; sleep 1; done
  fail "$what"
}
running() { pgrep -x $proc; }
stopped() { ! running; }

# Ausgangslage: Szene mit Bild, fremdes Plugin, unser Plugin
rm -rf "$config"; mkdir -p "$config/basic/scenes" "$config/basic/profiles/Test" "$plugins" "$demo" "$work/Bilder ä" "$config/logs"
cp -R "$plugin" "$plugins/"
echo demo > "$demo/demo.txt"; ln -s demo.txt "$demo/link.txt"
printf 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==' | base64 -d > "$work/Bilder ä/bild.png"
cat > "$config/global.ini" <<X
[General]
FirstRun=true
EnableAutoUpdates=false
LastVersion=553648131
InfoIncrement=1000
MacOSPermissionsDialogLastShown=1000
X
cat > "$config/user.ini" <<X
[General]
FirstRun=true

[Basic]
Profile=Test
ProfileDir=Test
SceneCollection=Sammlung
SceneCollectionFile=Sammlung
X
printf '[General]\nName=Test\n' > "$config/basic/profiles/Test/basic.ini"
cat > "$config/basic/scenes/Sammlung.json" <<X
{"name":"Sammlung","current_scene":"Szene","current_program_scene":"Szene","scene_order":[{"name":"Szene"}],"groups":[],"sources":[
{"name":"Bild","id":"image_source","versioned_id":"image_source","uuid":"00000000-0000-4000-8000-000000000001","enabled":true,"settings":{"file":"$work/Bilder ä/bild.png"}},
{"name":"Szene","id":"scene","versioned_id":"scene","uuid":"00000000-0000-4000-8000-000000000002","enabled":true,"settings":{"id_counter":1,"custom_size":false,"items":[{"name":"Bild","source_uuid":"00000000-0000-4000-8000-000000000001","visible":true,"id":1,"align":5,"pos":{"x":0.0,"y":0.0},"scale":{"x":1.0,"y":1.0}}]}}]}
X

echo "== Backup"
OFB_BACKUP="$work/test.zip" OFB_QUIT=1 "$obs" --multi --disable-updater > "$work/out.txt" 2>&1 &
waitfor 90 "Backup wurde nicht erstellt" test -f "$work/test.zip"
waitfor 40 "OBS hat sich nicht beendet" stopped
unzip -tq "$work/test.zip" || fail "ZIP beschaedigt"
unzip -l "$work/test.zip" | grep -q 'assets/bild.png' || fail "Bild fehlt im Backup"

echo "== Neuer Rechner"
rm -rf "$work/Bilder ä" "$demo" "$config/basic/scenes" "$config/basic/profiles"

echo "== Wiederherstellung"
OFB_RESTORE="$work/test.zip" "$obs" --multi --disable-updater > "$work/out.txt" 2>&1 &
finished() { grep -h 'restore finished, plugins ok' "$config"/logs/*.txt; }
waitfor 120 "Wiederherstellung wurde nicht abgeschlossen" finished
sleep 3
running >/dev/null || fail "OBS laeuft nach dem Neustart nicht"
want="$config/plugin_config/obs-full-backup/assets/bild.png"
test -f "$want" || fail "Bild wurde nicht wiederhergestellt"
grep -qF "$want" "$config/basic/scenes/Sammlung.json" || fail "Pfad in der Szene ist falsch"
grep -q demo "$demo/demo.txt" && test -L "$demo/link.txt" || fail "Fremdes Plugin fehlt"
ls "$plugins" | grep -q '^obs-full-backup' || fail "Eigenes Plugin ist verschwunden"
grep -h "source: 'Bild'" "$config"/logs/*.txt >/dev/null || fail "Szene wurde nicht geladen"
cat "$restorelog"
pkill -x $proc || true
echo "Backup und Wiederherstellung in OBS erfolgreich"
