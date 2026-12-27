# Backup Helper

[English](README.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · **Español** · [Русский](README.ru.md) · [日本語](README.ja.md) · [简体中文](README.zh-CN.md)

> ¿Siempre te ha molestado lo difícil que es hacer una copia de seguridad de OBS? Imagina que tienes tu OBS perfectamente
> configurado y justo entonces tienes que restablecer tu PC. ¿O quieres la misma configuración de OBS en otro equipo?
> ¡Entonces este plugin es justo para ti!

Guarda todo [OBS Studio](https://obsproject.com) 33+ en un único archivo ZIP y lo restaura. Windows, Linux, macOS.

<img src="docs/es-ES.png" width="420" alt="Ventana del plugin">

## Instalación

- Descargar el paquete desde las releases, descomprimirlo, cerrar OBS
- **Windows:** ejecutar `install.cmd`
- **Windows, OBS portátil:** copiar la carpeta `obs-full-backup` en `<OBS>/plugins/`
- **Linux (x86_64, también Flatpak):** `bash install.sh`
- **macOS 12+:** `bash install.sh` en el Terminal (sin firma de Apple, el script elimina el bloqueo de descarga)
- En OBS: **Herramientas → Copia de seguridad y restauración**

## Contenido

- Escenas, fuentes, perfiles, ajustes, temas
- Plugins de terceros y sus ajustes (Linux: solo de la carpeta del usuario)
- Todos los archivos multimedia en uso, incluidos overlays HTML y scripts
- No incluido: grabaciones, registros, caché del navegador, tipografías
- **Atención:** el ZIP contiene claves de transmisión y credenciales sin cifrar

## Restauración

- OBS se reinicia automáticamente, todas las rutas se adaptan
- Archivos multimedia en una sola carpeta, a tu elección
- Los archivos existentes nunca se sobrescriben
- El estado anterior se conserva como `obs-studio.before-restore-<fecha>`
- También entre Windows, Linux y macOS, pero sin plugins; hay que volver a configurar cámara, audio y captura de pantalla

## Nota

- Código, traducciones y textos creados en gran parte con IA (Claude Code), probados automáticamente en Windows, Linux y macOS
- Proyecto independiente, sin relación con el proyecto OBS

## Licencia

GPL-2.0-or-later, incluye miniz (MIT)
