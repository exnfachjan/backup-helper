# Backup Helper

[English](README.md) · **Deutsch** · [Français](README.fr.md) · [Español](README.es.md) · [Русский](README.ru.md) · [日本語](README.ja.md) · [简体中文](README.zh-CN.md)

> Hat es dich schon immer gestört, dass OBS sich schlecht backuppen lässt? Stell dir vor, du hast dein OBS perfekt
> eingestellt, und genau dann musst du deinen PC resetten? Oder du willst das gleiche OBS-Setup auf einer anderen Hardware
> haben? Das Plugin ist dann für dich genau richtig!

Sichert [OBS Studio](https://obsproject.com) 33+ komplett in eine ZIP-Datei und stellt es wieder her. Windows, Linux, macOS.

<img src="docs/de-DE.png" width="420" alt="Plugin-Fenster">

## Installieren

- Paket aus den Releases laden, entpacken, OBS beenden
- **Windows:** `install.cmd` starten
- **Windows, portables OBS:** Ordner `obs-full-backup` nach `<OBS>/plugins/` kopieren
- **Linux (x86_64, auch Flatpak):** `bash install.sh`
- **macOS 12+:** `bash install.sh` im Terminal (nicht von Apple signiert, das Skript hebt die Download-Sperre auf)
- In OBS: **Werkzeuge → Backup und Wiederherstellung**

## Enthalten

- Szenen, Quellen, Profile, Einstellungen, Themes
- Fremd-Plugins samt Einstellungen (Linux: nur aus dem Benutzerordner)
- Alle verwendeten Medien, auch HTML-Overlays und Skripte
- Nicht enthalten: Aufnahmen, Logs, Browser-Cache, Schriftarten
- **Achtung:** Die ZIP enthält Stream-Keys und Zugangsdaten im Klartext

## Wiederherstellen

- OBS startet automatisch neu, alle Pfade werden angepasst
- Medien landen in einem Ordner, frei wählbar
- Vorhandene Dateien dort werden nie überschrieben
- Der vorherige Stand bleibt als `obs-studio.before-restore-<Zeit>` erhalten
- Auch zwischen Windows, Linux und macOS, dann aber ohne Plugins; Kamera, Ton und Bildschirmaufnahme neu einrichten

## Hinweis

- Code, Übersetzungen und Texte sind größtenteils mit KI (Claude Code) entstanden, automatisch getestet unter Windows, Linux und macOS
- Unabhängiges Projekt, nicht mit dem OBS-Projekt verbunden

## Lizenz

GPL-2.0-or-later, enthält miniz (MIT)
