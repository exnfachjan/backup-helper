# Backup Helper

**English** · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Русский](README.ru.md) · [日本語](README.ja.md) · [简体中文](README.zh-CN.md)

> Has it always bothered you how hard it is to back up OBS? Imagine your OBS is set up perfectly, and right then you have to
> reset your PC. Or do you want the same OBS setup on different hardware? Then this plugin is exactly right for you!

Backs up all of [OBS Studio](https://obsproject.com) 33+ to one ZIP file and restores it. Windows, Linux, macOS.

<img src="docs/en-US.png" width="420" alt="Plugin window">

## Install

- Download the package from the releases, extract it, close OBS
- **Windows:** run `install.cmd`
- **Windows, portable OBS:** copy the `obs-full-backup` folder to `<OBS>/plugins/`
- **Linux (x86_64, including Flatpak):** `bash install.sh`
- **macOS 12+:** `bash install.sh` in Terminal (not signed by Apple, the script lifts the download block)
- In OBS: **Tools → Backup and Restore**

## Included

- Scenes, sources, profiles, settings, themes
- Third-party plugins and their settings (Linux: only from the user folder)
- All media used, including HTML overlays and scripts
- Not included: recordings, logs, browser cache, fonts
- **Warning:** the ZIP contains stream keys and logins in plain text

## Restore

- OBS restarts automatically, all paths are adjusted
- Media goes into one folder, which you can choose
- Existing files there are never overwritten
- The previous state is kept as `obs-studio.before-restore-<time>`
- Works between Windows, Linux and macOS, but without plugins; set up camera, audio and screen capture again

## Note

- Large parts of the code, translations and docs were written with AI (Claude Code); automatically tested on Windows, Linux and macOS
- Independent project, not affiliated with the OBS Project

## License

GPL-2.0-or-later, includes miniz (MIT)
