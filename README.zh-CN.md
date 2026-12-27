# Backup Helper

[English](README.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Русский](README.ru.md) · [日本語](README.ja.md) · **简体中文**

> 是不是一直很烦恼 OBS 难以备份？想象一下：你刚把 OBS 调到完美，偏偏这时电脑需要重置。又或者，你想在另一台设备上使用同样的 OBS 配置？
> 那么这个插件正适合你！

将整个 [OBS Studio](https://obsproject.com) 33+ 备份到一个 ZIP 文件并可恢复。支持 Windows、Linux、macOS。

<img src="docs/zh-CN.png" width="420" alt="插件窗口">

## 安装

- 从 Releases 下载安装包，解压，关闭 OBS
- **Windows：** 运行 `install.cmd`
- **Windows 便携版 OBS：** 将 `obs-full-backup` 文件夹复制到 `<OBS>/plugins/`
- **Linux（x86_64，含 Flatpak）：** `bash install.sh`
- **macOS 12+：** 在终端运行 `bash install.sh`（无 Apple 签名，脚本会解除下载限制）
- 在 OBS 中：**工具 → 备份与恢复**

## 备份内容

- 场景、来源、配置文件、设置、主题
- 第三方插件及其设置（Linux：仅限用户文件夹）
- 所有使用中的媒体，包括 HTML 叠加层和脚本
- 不包括：录像、日志、浏览器缓存、字体
- **注意：** ZIP 包含未加密的推流密钥和登录信息

## 恢复

- OBS 自动重启，所有路径自动调整
- 媒体统一放在一个文件夹中，位置可自选
- 绝不覆盖已有文件
- 之前的状态保留为 `obs-studio.before-restore-<时间>`
- 可在 Windows、Linux 和 macOS 之间迁移，但不含插件；摄像头、音频和屏幕采集需重新设置

## 说明

- 代码、翻译和文档大部分由 AI（Claude Code）编写，并在 Windows、Linux 和 macOS 上自动测试
- 独立项目，与 OBS 项目无关联

## 许可证

GPL-2.0-or-later，包含 miniz (MIT)
