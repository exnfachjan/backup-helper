# Backup Helper

[English](README.md) · [Deutsch](README.de.md) · **Français** · [Español](README.es.md) · [Русский](README.ru.md) · [日本語](README.ja.md) · [简体中文](README.zh-CN.md)

> Ça vous a toujours agacé qu'OBS soit si difficile à sauvegarder ? Imaginez : votre OBS est parfaitement réglé, et c'est
> justement là que vous devez réinitialiser votre PC. Ou vous voulez la même configuration OBS sur une autre machine ?
> Alors ce plugin est fait pour vous !

Sauvegarde tout [OBS Studio](https://obsproject.com) 33+ dans un seul fichier ZIP et le restaure. Windows, Linux, macOS.

<img src="docs/fr-FR.png" width="420" alt="Fenêtre du plugin">

## Installation

- Télécharger le paquet depuis les releases, le décompresser, fermer OBS
- **Windows :** lancer `install.cmd`
- **Windows, OBS portable :** copier le dossier `obs-full-backup` dans `<OBS>/plugins/`
- **Linux (x86_64, Flatpak compris) :** `bash install.sh`
- **macOS 12+ :** `bash install.sh` dans le Terminal (non signé par Apple, le script lève le blocage de téléchargement)
- Dans OBS : **Outils → Sauvegarde et restauration**

## Contenu

- Scènes, sources, profils, paramètres, thèmes
- Plugins tiers et leurs paramètres (Linux : uniquement depuis le dossier utilisateur)
- Tous les médias utilisés, y compris overlays HTML et scripts
- Non inclus : enregistrements, journaux, cache du navigateur, polices
- **Attention :** le ZIP contient des clés de stream et des identifiants en clair

## Restauration

- OBS redémarre automatiquement, tous les chemins sont adaptés
- Médias regroupés dans un dossier au choix
- Les fichiers déjà présents ne sont jamais écrasés
- L'état précédent est conservé sous `obs-studio.before-restore-<date>`
- Possible entre Windows, Linux et macOS, mais sans les plugins ; caméra, audio et capture d'écran à reconfigurer

## Remarque

- Code, traductions et textes créés en grande partie avec l'IA (Claude Code), testés automatiquement sous Windows, Linux et macOS
- Projet indépendant, sans lien avec le projet OBS

## Licence

GPL-2.0-or-later, contient miniz (MIT)
